import time
import os
import math
from media.sensor import *
from media.display import *
from media.media import *
from machine import FPIOA
from machine import Pin
from machine import UART

sensor = None

# ===== 阈值参数（按现场调） =====
# 九宫格的唯一特征 = 外黑框 + 内部十字黑线，构成一整个【连通的黑色结构】。
#   棋盘上其他放棋子的红色区没有这套黑网格，所以找"最大黑色连通块"即可
#   唯一锁定九宫格：blob 整体连通→不会缩到单个小格；纯红区无黑结构→不会扩到整块棋盘。
black = (0, 90)             # 黑色二值化阈值（灰度）：上限放宽到80，让整条黑线都通过
                            #   （之前50太严，黑线只剩稀疏碎片）。现场用左上角二值图标定。
                            #   若红底也开始变白，再往下收一点。
GRID_DILATE = 2             # 膨胀次数：把断裂的黑线碎片连成一个完整"井"字 blob。
                            #   二值图里网格没连成整块就继续调大。
GRID_PIX_MIN = 300          # (保留)预留的像素阈值。
DEBUG_GRID = False          # 调试开关：True 时左上角叠二值图、框出所有 blob。标定完改 False。
WHITE_THR = [(180, 255)]    # 白棋：真正的高亮度区间（白色物体灰度通常>200）。
                            #   现场标定：能稳定检出后再收紧下限排除红底反光。
BLACK_THR = [(0, 91)]       # 黑棋：低亮度。靠 piece_ok() 的面积/长宽比与黑线区分。
# ---- 格子内棋子判定（采样格子中心区域，按亮/暗像素占比判定，抗反光抗错位）----
CELL_ROI_RATIO = 0.5        # 中心采样区边长 = 单格边长 * 此比例。取半格，容忍网格错位
                            #   又不碰到边界黑线。格线错位大就调小(0.4)，小则可调大。
CELL_BLACK_V = 91           # 下四分位灰度 < 此值判黑棋。红底~76，故设在其下。现场标定。
CELL_WHITE_V = 180          # 上四分位灰度 > 此值判白棋。现场标定。
DIAMOND_TOP_DX = 8           # 菱形上尖 x 微调(像素)：正=右移，修正网格上半部偏左。
                             #   现场看蓝线顶部对齐真实黑线来调，不偏就设0。
PIECE_MIN_AREA = 1000        # 棋子最小外接框面积
PIECE_MAX_AREA = 8000       # 棋子最大外接框面积
RECT_MIN_AREA = 14000        # 棋盘矩形最小【外接框面积】：小于此值的 blob 当碎块丢弃
RECT_MAX_AREA = 20000       # 棋盘矩形最大【外接框面积】：大于此值当背景大矩形/边框误检
                             #   丢弃。现场看九宫格实际 bw*bh 落在 MIN~MAX 之间来标定。

# ===== 串口接收状态 =====
rx_state = 0                # 0=等待触发, 1=采集分组
cur_group = []              # 当前正在收集的一组（3字节）
groups = []                 # 已收齐的分组（最多4组）

# ===== 视觉结果缓存（每帧更新，命令到来时查表用） =====
g_grid = None               # 9个格子中心，按编号1~9
g_white = []                # 两侧白棋中心列表，从上到下，索引0=第1个
g_black = []                # 两侧黑棋中心列表，从上到下，索引0=第1个
g_white_cand = []           # 当前帧全部白棋候选（含格子上的，未排除棋盘）
g_black_cand = []           # 当前帧全部黑棋候选（含格子上的，未排除棋盘）
g_corners = None            # 当前棋盘排序角点 [左上,右上,右下,左下]
g_is_diamond = False        # 当前棋盘朝向：True=旋转45°菱形, False=正放矩形
g_board_color = [0] * 9     # 每帧识别的格子颜色：0=空, 1=白棋, 2=黑棋
g_cmd_color = [0] * 9       # 上次响应命令时的棋盘颜色快照，用于检测移动/作弊
g_mode = 4                  # 当前功能模式(4或5)，决定颜色→角色(机器3/人1)的映射


def get_line_intersection(line1, line2):
    """计算两条对角线的交点，得到矩形中心"""
    (x1, y1), (x2, y2) = line1
    (x3, y3), (x4, y4) = line2

    A1 = y2 - y1
    B1 = x1 - x2
    C1 = A1 * x1 + B1 * y1

    A2 = y4 - y3
    B2 = x3 - x4
    C2 = A2 * x3 + B2 * y3

    det = A1 * B2 - A2 * B1
    if det == 0:
        return ((x1 + x3) / 2, (y1 + y3) / 2)
    x = (B2 * C1 - B1 * C2) / det
    y = (A1 * C2 - A2 * C1) / det
    return (x, y)


def sort_corners(corners, center):
    """
    把四边形的4个顶点按相对中心的方位统一排成 [TL, TR, BR, BL]
    （左上、右上、右下、左下），同时判断是【正放矩形】还是【旋转45°菱形】。
    - 正矩形：有一条近水平的顶边（最上两点 y 接近）。
    - 菱形：顶部是单个尖端（次高点明显低于最高点）。
    返回 (sorted4, is_diamond)。sorted4 填入 interp_quad 的 [TL,TR,BR,BL]，
    u=左→右、v=上→下，对两种朝向都贴合。
    """
    cx, cy = center
    # ---- 判朝向：用外框边与水平线的夹角。正矩形边≈0°/90°，菱形边≈45° ----
    # 取最上点，连它的两条邻边，算每条边相对水平线的倾角(0~90)，取较小者。
    #   接近45°→菱形；接近0°→正放。比"顶点y差"更稳，不受 min_corners 点序影响。
    top_i = min(range(4), key=lambda i: corners[i][1])
    p_top = corners[top_i]
    ang_min = 90.0
    for j in (top_i - 1, top_i + 1):
        q = corners[j % 4]
        dx = q[0] - p_top[0]
        dy = q[1] - p_top[1]
        if dx == 0 and dy == 0:
            continue
        ang = abs(math.degrees(math.atan2(abs(dy), abs(dx))))  # 0=水平,90=垂直
        ang = min(ang, 90.0 - ang)                             # 折到 0~45
        if ang < ang_min:
            ang_min = ang
    is_diamond = ang_min > 22.5     # >22.5° 偏向45°→菱形；否则正放
    if DEBUG_GRID:
        print("orient angle={:.1f} diamond={}".format(ang_min, is_diamond))

    if is_diamond:
        # 菱形：四尖 = 上/右/下/左极值点，恰好对应 [TL,TR,BR,BL] 的网格槽位，
        #   使 u=左→右尖、v=上→下尖。
        top    = min(corners, key=lambda p: p[1])
        bottom = max(corners, key=lambda p: p[1])
        left   = min(corners, key=lambda p: p[0])
        right  = max(corners, key=lambda p: p[0])
        # 上尖 x 微调：网格上半部相对真实黑线偏左时，正值把上尖右移，整体回正。
        top = (top[0] + DIAMOND_TOP_DX, top[1])
        return [top, right, bottom, left], True

    # 正矩形：按 y 分上下两组，各组再按 x 分左右 -> [TL,TR,BR,BL]
    pts = sorted(corners, key=lambda p: p[1])
    top_two = sorted(pts[:2], key=lambda p: p[0])     # 上边两点：左、右
    bot_two = sorted(pts[2:], key=lambda p: p[0])     # 下边两点：左、右
    tl, tr = top_two[0], top_two[1]
    bl, br = bot_two[0], bot_two[1]
    return [tl, tr, br, bl], False


def interp_quad(corners, u, v):
    """
    在四边形内做双线性插值取点。
    corners: [左上, 右上, 右下, 左下]
    u: 横向比例(0=左,1=右)  v: 纵向比例(0=上,1=下)
    矩形倾斜/透视时也能正确取到内部点。
    """
    TL, TR, BR, BL = corners
    top_x = (1 - u) * TL[0] + u * TR[0]
    top_y = (1 - u) * TL[1] + u * TR[1]
    bot_x = (1 - u) * BL[0] + u * BR[0]
    bot_y = (1 - u) * BL[1] + u * BR[1]
    x = (1 - v) * top_x + v * bot_x
    y = (1 - v) * top_y + v * bot_y
    return (int(round(x)), int(round(y)))


def cell_index(col, row, is_diamond):
    """
    (col,row) -> 格子列表索引(=编号-1)。col=列(左→右0..2), row=行(上→下0..2)。
    正矩形：最右下=1，向左=2…（右下 col=2,row=2 为1号）：
        7 8 9
        4 5 6   ->  idx=(2-col)+(2-row)*3
        1 2 3
    菱形(旋转45°)：右尖=1，每列从上往下，列向左递增：
              上尖7
           8        4
       左尖9   5   右尖1   ->  idx=(2-col)*3+row
           6        2
              下尖3
    """
    if is_diamond:
        return (2 - col) * 3 + row
    return (2 - col) + (2 - row) * 3


def get_grid_centers(corners, is_diamond):
    """将四边形等分 3x3，按朝向编号返回9个中心点，列表索引=编号-1。"""
    centers = [None] * 9
    for row in range(3):
        for col in range(3):
            u = (col + 0.5) / 3.0
            v = (row + 0.5) / 3.0
            centers[cell_index(col, row, is_diamond)] = \
                interp_quad(corners, u, v)
    return centers


def piece_ok(b):
    """棋子外接框筛选：近似圆/方、面积合适"""
    w, h = b.w(), b.h()
    if w == 0 or h == 0:
        return False
    ar = w / h
    if ar < 0.6 or ar > 1.7:
        return False
    area = w * h
    if area < PIECE_MIN_AREA or area > PIECE_MAX_AREA:
        return False
    return True


def in_box(cx, cy, box):
    """点是否落在棋盘外接框内"""
    if box is None:
        return False
    x0, y0, x1, y1 = box
    return x0 <= cx <= x1 and y0 <= cy <= y1


def detect_pieces(gray):
    """
    在灰度图上检测两侧棋子候选，按颜色分组。
    返回 (white_list, black_list)，元素为 (cx, cy)，未过滤棋盘、未排序。
    """
    whites = []
    blacks = []
    for b in gray.find_blobs(WHITE_THR, pixels_threshold=PIECE_MIN_AREA,
                             area_threshold=PIECE_MIN_AREA, merge=True):
        if piece_ok(b):
            whites.append((b.cx(), b.cy()))
    for b in gray.find_blobs(BLACK_THR, pixels_threshold=PIECE_MIN_AREA,
                             area_threshold=PIECE_MIN_AREA, merge=True):
        if piece_ok(b):
            blacks.append((b.cx(), b.cy()))
    return whites, blacks


def push_u16(packet, v):
    """向数据包追加一个16位无符号数，高位在前"""
    v = max(0, min(0xFFFF, int(v)))
    packet.append((v >> 8) & 0xFF)
    packet.append(v & 0xFF)


def send_place(resp):
    """
    功能三：返回大数组（4个小数组）
    每个小数组 = 棋子中心(cx,cy) + 目标格子中心(cx,cy)
    数据包: [0xAA][0x04][scx_h scx_l scy_h scy_l tcx_h tcx_l tcy_h tcy_l]x4[0xAF]
    """
    global uart2
    packet = [0xAA, 0x04]
    for (pcx, pcy, tcx, tcy) in resp:
        push_u16(packet, pcx)
        push_u16(packet, pcy)
        push_u16(packet, tcx)
        push_u16(packet, tcy)
    out = bytes(packet) + bytes([0xAF])   # 帧尾固定 0xAF
    uart2.write(out)
    print("TX place:", resp, "->", " ".join("{:02X}".format(x) for x in out))


def build_and_send(groups):
    """
    将收到的4组命令 [颜色,棋子序号,目标格子] 解析为坐标并发送。
    颜色字节: 0x01=白棋, 其它(0xFF/-1)=黑棋。
    """
    resp = []
    for g in groups:
        color = 1 if g[0] == 1 else -1
        piece_idx = g[1]
        target_cell = g[2]

        # 查棋子中心
        lst = g_white if color == 1 else g_black
        if 1 <= piece_idx <= len(lst):
            pcx, pcy = lst[piece_idx - 1]
        else:
            pcx, pcy = 0, 0  # 未识别到该棋子

        # 查目标格子中心
        if g_grid is not None and 1 <= target_cell <= 9:
            tcx, tcy = g_grid[target_cell - 1]
        else:
            tcx, tcy = 0, 0  # 未识别到棋盘

        resp.append((pcx, pcy, tcx, tcy))
    send_place(resp)


def classify_cell(gray, corners, col, row):
    """
    判定某个格子里的棋子颜色：0=空, 1=白棋, 2=黑棋。
    采样格子【中心区域】(边长=单格边长*CELL_ROI_RATIO，随格子大小自适应，
    容忍网格错位又不碰边界黑线)，统计其中暗像素/亮像素的占比：
      暗像素(<CELL_BLACK_V)占比高 -> 黑棋；亮像素(>CELL_WHITE_V)占比高 -> 白棋。
    用占比而非均值：棋子偏心或有反光时，只要中心区有一撮够暗/够亮的像素即可命中。
    """
    iw = gray.width()
    ih = gray.height()
    # 格子中心
    cx, cy = interp_quad(corners, (col + 0.5) / 3.0, (row + 0.5) / 3.0)
    # 由相邻格中心的间距估算单格边长，采样区取其一定比例
    cx2, cy2 = interp_quad(corners, (col + 1.5) / 3.0, (row + 0.5) / 3.0)
    cell_w = math.sqrt((cx2 - cx) ** 2 + (cy2 - cy) ** 2)
    side = max(6, int(cell_w * CELL_ROI_RATIO))
    half = side // 2
    # 钳到图像内，保证 ROI 不越界
    cx = min(max(cx, half), iw - half - 1)
    cy = min(max(cy, half), ih - half - 1)
    x0 = cx - half
    y0 = cy - half
    w = min(side, iw - x0)
    h = min(side, ih - y0)
    if w <= 0 or h <= 0:
        return 0

    stats = gray.get_statistics(roi=(x0, y0, w, h))
    # 用四分位数判定：下四分位很低 -> 中心区存在成片暗像素(黑棋)；
    #                 上四分位很高 -> 存在成片亮像素(白棋)。抗反光/偏心。
    q1 = stats.lq()   # 下四分位(25%)
    q3 = stats.uq()   # 上四分位(75%)
    if q1 < CELL_BLACK_V:
        return 2      # 黑棋：至少 1/4 像素比红底还暗
    if q3 > CELL_WHITE_V:
        return 1      # 白棋：至少 1/4 像素明显偏亮
    return 0          # 红底=空


def update_board_state(gray):
    """
    每帧调用：识别九个格子的颜色，存入 g_board_color。0=空, 1=白棋, 2=黑棋。
    每格用 classify_cell 采样中心区、按暗/亮像素占比判定，避开边界黑线干扰。
    编号按朝向(g_is_diamond)选规则，与 get_grid_centers 一致。
    """
    global g_board_color

    color = [0] * 9
    if g_corners is not None:
        for row in range(3):
            for col in range(3):
                idx = cell_index(col, row, g_is_diamond)
                color[idx] = classify_cell(gray, g_corners, col, row)

    g_board_color = color


def board_roles(mode):
    """
    把当前格子颜色映射成角色数组：机器=3, 人=1, 空=0。
    功能四：机器黑(2)、人白(1)；功能五：人黑(2)、机器白(1)。
    """
    if mode == 4:
        white_role, black_role = 1, 3   # 白=人, 黑=机器
    else:
        white_role, black_role = 3, 1   # 白=机器, 黑=人
    roles = []
    for c in g_board_color:
        if c == 1:
            roles.append(white_role)
        elif c == 2:
            roles.append(black_role)
        else:
            roles.append(0)
    return roles


def detect_cheat_move(mode):
    """
    检测作弊：只有【装置(机器)下过的棋子】被挪动才算作弊。
    机器颜色：功能四机器执黑(g_board_color==2)，功能五机器执白(==1)。
    以收到 6 时存下的快照 g_cmd_color 与当前 g_board_color 比对：
      某格原本是机器棋子、现在变空 -> 该机器棋子被挪走 = 作弊。
    返回 (from_cell, to_cell)（1~9）；未作弊返回 None。
    """
    machine_color = 2 if mode == 4 else 1   # 4:机器黑=2  5:机器白=1

    # 原本是机器棋子、现在变空的格 = 被挪走的机器棋子起点
    gone = [i for i in range(9)
            if g_cmd_color[i] == machine_color and g_board_color[i] == 0]
    if not gone:
        return None                      # 机器棋子没被挪动 -> 未作弊
    from_cell = gone[0]

    # 落点：原本空、现在出现机器颜色棋子的格（机器棋子被搬到的新位置）
    appeared = [i for i in range(9)
                if g_cmd_color[i] == 0 and g_board_color[i] == machine_color]
    if appeared:
        to_cell = appeared[0]
    else:
        to_cell = from_cell              # 兜底：没识别到落点

    return (from_cell + 1, to_cell + 1)


def send_board(mode):
    """
    未作弊时发送整盘状况。
    数据包: [0xAA][cell1..cell9][0xAF]，每格 0=空/1=人/3=机器。
    """
    global uart2
    roles = board_roles(mode)
    packet = [0xAA] + [r & 0xFF for r in roles]
    out = bytes(packet) + bytes([0xAF])   # 帧尾固定 0xAF
    uart2.write(out)
    print("TX board mode={} {} ->".format(mode, roles),
          " ".join("{:02X}".format(x) for x in out))


def send_move(from_cell, to_cell):
    """
    发送棋子移动数据（人作弊：挪动了一颗已有棋子）。
    数据包: [0xBB][变动前格号][变动后格号][0xC4]，共4字节。
    """
    global uart2
    packet = [0xBB, from_cell & 0xFF, to_cell & 0xFF]
    out = bytes(packet) + bytes([0xC4])   # 与主控的挪棋帧解析格式一致
    uart2.write(out)
    print("TX move: {} -> {} ->".format(from_cell, to_cell),
          " ".join("{:02X}".format(x) for x in out))


def poll_uart():
    """轮询串口接收，驱动命令状态机"""
    global rx_state, cur_group, groups, g_cmd_color, g_mode
    n = uart2.any()
    if not n:
        return
    data = uart2.read(n)
    if not data:
        return
    print("RX:", " ".join("{:02X}".format(x) for x in data))
    for b in data:
        if rx_state == 0:
            # 等待触发
            if b == 3:
                # 功能三：进入采集模式
                rx_state = 1
                groups = []
                cur_group = []
            elif b == 6:
                # 数字6：装置每次下完棋后发来。仅记录当前棋盘快照，不回发数据。
                #   后续收到 4/5 时，用此快照与当时盘面比对是否有机器棋子被挪动。
                g_cmd_color = list(g_board_color)
                print("SNAP(6):", g_cmd_color)
            elif b == 4:
                # 功能四：机器黑、人白。收到 4 -> 直接发当前整盘状况
                #   0xAA + 9 格(0空/1人/3机器)。
                g_mode = 4
                send_board(4)
            elif b == 5:
                # 功能五：人黑先下、机器白。收到 5 -> 直接发当前整盘状况
                #   0xAA + 9 格(0空/1人/3机器)。
                g_mode = 5
                send_board(5)
        else:
            # 采集分组，每3字节一组
            cur_group.append(b)
            if len(cur_group) == 3:
                groups.append(cur_group)
                cur_group = []
                if len(groups) == 4:
                    build_and_send(groups)
                    rx_state = 0
                    groups = []


try:
    print("chess_place")
    fpioa = FPIOA()
    fpioa.set_function(11, FPIOA.UART2_TXD)
    fpioa.set_function(12, FPIOA.UART2_RXD)
    uart2 = UART(UART.UART2, 115200)

    sensor = Sensor()
    sensor.reset()
    sensor.set_framesize(Sensor.QVGA)
    sensor.set_pixformat(Sensor.RGB565)
    time.sleep(1)

    Display.init(Display.ST7701, width=800, height=480, to_ide=True)
    MediaManager.init()
    sensor.run()
    clock = time.clock()

    # 矩形检测保持缓存：丢失时沿用上一帧角点，最多保持 MAX_HOLD 帧。
    # 棋盘静止，棋子遮挡边线导致漏检时靠它持续预判出矩形（值放大以覆盖遮挡）。
    hold_corners = None
    hold_count = 0
    MAX_HOLD = 60

    # 角点跨帧平滑(EMA)状态：消除 min_corners 的逐帧抖动。
    smooth_corners = None       # 上一帧平滑后的角点 [[x,y]*4]
    smooth_diamond = False      # 上一帧朝向，变化时重置平滑
    SMOOTH_A = 0.3              # 平滑系数(0~1)：越小越稳、跟随越慢。抖就调小(0.2)。

    orient_done = False         # 上电朝向是否已判定(判定后不再重判)
    orient_last = None          # 上一帧朝向，用于连续一致计数
    orient_count = 0            # 朝向连续一致的帧数
    ORIENT_CONFIRM = 8          # 连续 N 帧朝向一致才判定，跳过上电初期不稳定帧

    while True:
        clock.tick()
        os.exitpoint()

        img = sensor.snapshot(chn=CAM_CHN_ID_0)

        # 灰度缓冲 gray：检测棋子 + 后面采样格子中心亮度都用它（保持原始灰度）。
        gray = img.to_grayscale(copy=True)
        white_cand, black_cand = detect_pieces(gray)
        # 缓存全部候选（含格子上的棋子），供功能四/七判断格子状况
        g_white_cand = white_cand
        g_black_cand = black_cand

        # ===== 找最大黑色连通块定位九宫格 =====
        # 九宫格外框+内部十字线是一整块连通的黑色结构。find_rects 会被内部网格线
        # 干扰(内部小格竞争、外框拼不出)，细框更难检出；改用黑色 blob：把网格连成
        # 一整块，取最大 blob，用 min_corners() 拿它的旋转外接四边形——
        # 菱形时四角≈4个尖端、正矩形时≈4个角，两种朝向都能定位。
        max_corners = None
        max_area = 0
        gbin = gray.copy()
        gbin.binary([black])
        # 闭运算：dilate 把细黑线连成整块网格，再 erode【同样次数】收回原边界。
        #   只 dilate 不 erode 会把 blob 向外撑大一圈 -> min_corners 框比真实矩形大。
        gbin.dilate(GRID_DILATE)
        gbin.erode(GRID_DILATE)
        blobs = gbin.find_blobs([(1, 255)], pixels_threshold=GRID_PIX_MIN,
                                area_threshold=GRID_PIX_MIN, merge=False)
        if DEBUG_GRID:
            img.draw_image(gbin.to_rgb565(copy=True), 0, 0)
            cnt = 0 if blobs is None else len(blobs)
            if blobs:
                for b in blobs:
                    img.draw_rectangle(b.rect(), color=(255, 255, 0), thickness=1)
            print("blobs={}".format(cnt))
        if blobs:
            best = None
            for b in blobs:
                bw, bh = b.w(), b.h()
                if bw == 0 or bh == 0:
                    continue
                area = bw * bh
                if area < RECT_MIN_AREA:      # 太小：排除碎块
                    continue
                if area > RECT_MAX_AREA:      # 太大：排除背景里更大的矩形/边框误检
                    continue
                ar = bw / bh
                if ar < 0.5 or ar > 2.0:      # 近方形，滤掉细长黑条
                    continue
                if area > max_area:
                    max_area = area
                    best = b
            if best is not None:
                # min_corners(): 最小旋转外接四边形的4个角点。菱形时≈上/右/下/左尖，
                #   正矩形时≈四角。顺序不定，交给 sort_corners 判朝向并排序。
                max_corners = best.min_corners()

        # 检测保持：丢失时沿用上一帧
        if max_corners is not None:
            hold_corners = max_corners
            hold_count = 0
        elif hold_corners is not None and hold_count < MAX_HOLD:
            max_corners = hold_corners
            hold_count += 1
        else:
            hold_corners = None

        box = None  # 棋盘外接框，用于排除棋子检测中的棋盘干扰
        g_corners = None
        if max_corners is not None:
            tmp_center = get_line_intersection(
                [max_corners[0], max_corners[2]],
                [max_corners[1], max_corners[3]]
            )
            sorted_corners, is_diamond = sort_corners(
                max_corners, (int(tmp_center[0]), int(tmp_center[1]))
            )
            # 跨帧平滑(EMA)：棋盘静止，min_corners 每帧的微小抖动逐点低通滤除。
            #   new = a*当前 + (1-a)*上一帧。SMOOTH_A 越小越稳但跟随越慢。
            #   朝向变化(矩形<->菱形)时重置，避免角点对应错乱。
            if smooth_corners is None or smooth_diamond != is_diamond:
                smooth_corners = [list(p) for p in sorted_corners]
            else:
                for i in range(4):
                    smooth_corners[i][0] = int(SMOOTH_A * sorted_corners[i][0] +
                                               (1 - SMOOTH_A) * smooth_corners[i][0])
                    smooth_corners[i][1] = int(SMOOTH_A * sorted_corners[i][1] +
                                               (1 - SMOOTH_A) * smooth_corners[i][1])
            smooth_diamond = is_diamond
            sorted_corners = [(p[0], p[1]) for p in smooth_corners]

            g_corners = sorted_corners      # 缓存供功能四/五判断格子状况
            g_is_diamond = is_diamond       # 缓存朝向，编号按朝向选规则

            # 上电后判断一次矩形朝向：需【连续多帧朝向一致】才定，跳过上电初期
            #   曝光未稳/摆放中的不稳定帧，避免过早锁定误判结果。
            #   旋转(菱形)则发 0xEE 45 0xFF，正放则不发。定了之后不再重判。
            if not orient_done:
                if is_diamond == orient_last:
                    orient_count += 1
                else:
                    orient_count = 1
                    orient_last = is_diamond
                if orient_count >= ORIENT_CONFIRM:
                    orient_done = True
                    if is_diamond:
                        uart2.write(bytes([0xEE, 0x45, 0xFF]))
                        print("TX orient: rotated -> EE 45 FF")
                    else:
                        print("orient: upright, no send")

            xs = [p[0] for p in sorted_corners]
            ys = [p[1] for p in sorted_corners]
            box = (min(xs), min(ys), max(xs), max(ys))

            # 绘制最大矩形（绿色）
            for i in range(4):
                p1 = sorted_corners[i]
                p2 = sorted_corners[(i + 1) % 4]
                img.draw_line(p1[0], p1[1], p2[0], p2[1],
                              color=(0, 255, 0), thickness=2)

            # 九宫格中心（编号1~9 列优先）并缓存
            g_grid = get_grid_centers(sorted_corners, is_diamond)

            # 绘制九宫格分割线（蓝色）：绿框已贴合，直接按 1/3、2/3 等分画。
            for k in (1, 2):
                # 竖线（沿 v 方向）
                a = interp_quad(sorted_corners, k / 3.0, 0.0)
                b2 = interp_quad(sorted_corners, k / 3.0, 1.0)
                img.draw_line(a[0], a[1], b2[0], b2[1],
                              color=(0, 0, 255), thickness=1)
                # 横线（沿 u 方向），两端都在 v=k/3 的等分点上，不加偏移才不会歪
                c = interp_quad(sorted_corners, 0.0, k / 3.0)
                d = interp_quad(sorted_corners, 1.0, k / 3.0)
                img.draw_line(c[0], c[1], d[0], d[1],
                              color=(0, 0, 255), thickness=1)

            # 标注格子编号
            for idx, (gx, gy) in enumerate(g_grid):
                img.draw_circle(gx, gy, 2, color=(255, 0, 0), thickness=1)
                img.draw_string_advanced(gx - 4, gy - 8, 15,
                                         str(idx + 1), color=(255, 0, 255))

        # ===== 用棋盘外接框过滤棋子候选，分组排序取前5 =====
        g_white = [p for p in white_cand if not in_box(p[0], p[1], box)]
        g_black = [p for p in black_cand if not in_box(p[0], p[1], box)]
        g_white.sort(key=lambda p: p[1])  # 从上到下
        g_black.sort(key=lambda p: p[1])
        g_white = g_white[:5]
        g_black = g_black[:5]

        # 标注棋子（白棋青色，黑棋黄色），编号从上到下
        for i, (px, py) in enumerate(g_white):
            img.draw_circle(px, py, 6, color=(0, 255, 255), thickness=2)
            img.draw_string_advanced(px + 7, py - 8, 15,
                                     "W{}".format(i + 1), color=(0, 255, 255))
        for i, (px, py) in enumerate(g_black):
            img.draw_circle(px, py, 6, color=(255, 255, 0), thickness=2)
            img.draw_string_advanced(px + 7, py - 8, 15,
                                     "B{}".format(i + 1), color=(255, 255, 0))

        # ===== 每帧更新棋盘状况（采样格子中心灰度，避开黑线干扰）=====
        update_board_state(gray)

        # ===== 处理串口命令 =====
        poll_uart()

        img.draw_string_advanced(10, 10, 15,
                                 "fps: {:.1f}".format(clock.fps()),
                                 color=(255, 0, 0))
        img.compressed_for_ide()
        Display.show_image(img, x=(800 - 320) // 2, y=(480 - 240) // 2)
        time.sleep_ms(10)

finally:
    if isinstance(sensor, Sensor):
        sensor.stop()
    Display.deinit()
    os.exitpoint(os.EXITPOINT_ENABLE_SLEEP)
    time.sleep_ms(100)
    MediaManager.deinit()

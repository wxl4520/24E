/**
 * ============================================================
 *  Tic-Tac-Toe AI 算法实现
 *
 *  算法核心: Minimax + Alpha-Beta 剪枝
 *  搜索深度: 全深度（最多9层），保证全局最优解
 *  时间复杂度: 最坏 O(9!)，实际远小于此（剪枝+对称性）
 *  栈空间占用: 约 9层 × 56字节 ≈ 500字节
 * ============================================================
 *
 *  井字棋必胜/保平策略简述：
 *
 *  【AI 先手（执黑）— 必胜策略】
 *    第1步: 占中心（位置5）→ 最优
 *           占角（1/3/7/9）→ 次优，但对手失误仍可胜
 *           占边（2/4/6/8）→ 最差，但仍可保平
 *    后续: 若对手失误，形成"双三"逼杀 → 必胜
 *
 *  【AI 后手（执白）— 保平争胜】
 *    第1步应对:
 *      对手占中心 → AI占角，后续保平
 *      对手占角   → AI占中心，后续保平
 *      对手占边   → AI占中心，有胜机
 *    后续: 若对手失误，抓住机会取胜
 *
 *  评分规则:
 *    AI 成三连:   +100 - depth (越早赢越好)
 *    人方成三连:  -100 + depth (越晚输越好)
 *    平局:         0
 *  启发式（未使用，全搜索已经足够）：
 *    中心位置价值高、角次之、边最次
 * ============================================================
 */

#include "tic_tac_toe_ai.h"
#include "oled_software_i2c.h"

/* ==================== 内部辅助宏 ==================== */

/* 根据 AI 颜色返回对应的棋盘值 */
#define AI_CELL(ai_is_black)    ((ai_is_black) ? CELL_AI_BLACK : CELL_HUMAN)
#define HUMAN_CELL(ai_is_black) ((ai_is_black) ? CELL_HUMAN    : CELL_AI_BLACK)

/* 棋盘位置索引: 0~8 → 棋盘号 1~9 */
#define POS_TO_IDX(p)  ((p) - 1)
#define IDX_TO_POS(i)  ((i) + 1)

/* ==================== 胜利线定义 ==================== */
/* 8条胜利线：3行 + 3列 + 2对角线 */
static const uint8_t WIN_LINES[8][3] = {
    {0, 1, 2},  /* 第1行: 位置1-2-3 */
    {3, 4, 5},  /* 第2行: 位置4-5-6 */
    {6, 7, 8},  /* 第3行: 位置7-8-9 */
    {0, 3, 6},  /* 第1列: 位置1-4-7 */
    {1, 4, 7},  /* 第2列: 位置2-5-8 */
    {2, 5, 8},  /* 第3列: 位置3-6-9 */
    {0, 4, 8},  /* 主对角线: 位置1-5-9 */
    {2, 4, 6}   /* 副对角线: 位置3-5-7 */
};

/* ==================== 内部函数声明 ==================== */

static int  minimax(uint8_t board[9], uint8_t depth, uint8_t is_max,
                    int alpha, int beta, uint8_t ai_cell, uint8_t human_cell);
static int  evaluate_line(const uint8_t board[9], const uint8_t line[3],
                          uint8_t ai_cell, uint8_t human_cell);
static int  check_winner(const uint8_t board[9], uint8_t ai_cell, uint8_t human_cell);
static int  is_board_full(const uint8_t board[9]);

/* ==================== API 实现 ==================== */

/**
 * @brief  寻找 AI 最佳落子位置
 *
 *  策略分档（对手水平未知时使用最优策略）：
 *    1. 棋盘为空且 AI 执黑 → 首选中心(5)，次选角(1/3/7/9)
 *    2. 一般情况 → 全深度 Minimax 搜索
 *
 *  启发式优化（开局阶段）：
 *    当棋盘上棋子 ≤ 1 时，跳过搜索直接用开局库，加速响应。
 */
uint8_t AI_FindBestMove(const uint8_t board[9], uint8_t ai_is_black)
{
    uint8_t ai_cell    = AI_CELL(ai_is_black);
    uint8_t human_cell = HUMAN_CELL(ai_is_black);

    /* 统计棋盘上已有的棋子数 */
    uint8_t total_pieces = 0;
    for (uint8_t i = 0; i < 9; i++) {
        if (board[i] != CELL_EMPTY) total_pieces++;
    }

    /* ---- 开局库优化 ---- */
    /* AI 先手，棋盘为空 → 根据经验直接返回中心 */
    if (total_pieces == 0 && ai_is_black) {
        /* 中心(5)是最优开局，但用户可通过串口屏指定 */
        /* 这里返回 0 表示"让调用者用串口屏配置的位置" */
        return 5;  /* 默认最优：中心 */
    }

    /* AI 后手，棋盘上仅1子（对手已走）→ 开局库应对 */
    if (total_pieces == 1) {
        /* 找对手落子位置 */
        for (uint8_t i = 0; i < 9; i++) {
            if (board[i] != CELL_EMPTY) {
                /* 对手占中心 → AI 占角 */
                if (i == 4) return 1;  /* 中心被占，占角1 */
                /* 对手占角/边 → AI 占中心 */
                return 5;
            }
        }
    }

    /* ---- 全深度 Minimax 搜索 ---- */
    int8_t best_score = -128;
    int8_t best_move  = -1;

    /* 生成所有候选走法并评估 */
    for (uint8_t i = 0; i < 9; i++) {
        if (board[i] != CELL_EMPTY) continue;

        /* 试走 */
        uint8_t board_copy[9];
        for (uint8_t j = 0; j < 9; j++) board_copy[j] = board[j];
        board_copy[i] = ai_cell;

        /* 人方应对（极小化） */
        int score = minimax(board_copy, 0, 0, -128, 127, ai_cell, human_cell);

        if (score > best_score) {
            best_score = score;
            best_move  = (int8_t)i;
        }
    }

    return (best_move >= 0) ? IDX_TO_POS((uint8_t)best_move) : 0;
}

/**
 * @brief  获取下一个可用棋子
 *
 *  黑棋 1~5 → bits 0~4 of used_mask
 *  白棋 6~10 → bits 5~9 of used_mask
 *
 *  返回棋子编号后自动标记为已使用。
 */
uint8_t AI_GetAvailablePiece(uint16_t *used_mask, uint8_t ai_is_black)
{
    uint16_t piece_bit;
    uint8_t  piece_num_start;

    if (ai_is_black) {
        piece_bit       = (uint16_t)1;
        piece_num_start = 1;        /* 黑棋 1~5 → bit 0~4 */
    } else {
        piece_bit       = (uint16_t)(1 << 5);
        piece_num_start = 6;        /* 白棋 6~10 → bit 5~9 */
    }

    for (uint8_t i = 0; i < 5; i++) {
        if ((*used_mask & piece_bit) == 0) {
            *used_mask |= piece_bit;          /* 标记已使用 */
            return piece_num_start + i;
        }
        piece_bit <<= 1;
    }

    return 0;  /* 无可用棋子 */
}

/**
 * @brief  判断棋局是否结束
 * @return GAME_ONGOING / GAME_AI_WIN / GAME_HUMAN_WIN / GAME_DRAW
 */
uint8_t AI_CheckGameOver(const uint8_t board[9])
{
    /* 同时检查黑棋和白棋是否成三连 */
    uint8_t black_win = 0;
    uint8_t white_win = 0;

    for (uint8_t w = 0; w < 8; w++) {
        uint8_t a = board[WIN_LINES[w][0]];
        uint8_t b = board[WIN_LINES[w][1]];
        uint8_t c = board[WIN_LINES[w][2]];

        if (a != CELL_EMPTY && a == b && b == c) {
            if (a == CELL_AI_BLACK) black_win = 1;
            if (a == CELL_HUMAN)    white_win = 1;
        }
    }

    if (black_win) return GAME_AI_WIN;       /* 机械臂(黑)获胜 */
    if (white_win) return GAME_HUMAN_WIN;    /* 人方(白)获胜 */

    /* 棋盘满了 → 平局 */
    if (is_board_full(board)) return GAME_DRAW;

    return GAME_ONGOING;
}

/**
 * @brief  局面静态评分（供调试/显示）
 *
 *  评分逻辑（启发式，不参与 Minimax）：
 *    成三连: ±100
 *    差一子成线（"活二"）: ±10 每条
 *    中心控制: ±3
 *    角控制: ±2 每个
 *
 *  正分 = AI 优势，负分 = 人方优势，0 = 均势
 */
int8_t AI_EvaluateBoard(const uint8_t board[9], uint8_t ai_is_black)
{
    uint8_t ai_cell    = AI_CELL(ai_is_black);
    uint8_t human_cell = HUMAN_CELL(ai_is_black);
    int8_t  score      = 0;

    /* 1. 检查是否有人获胜 */
    int winner = check_winner(board, ai_cell, human_cell);
    if (winner == 1)  return 100;
    if (winner == -1) return -100;

    /* 2. 每条线的潜力评分 */
    for (uint8_t w = 0; w < 8; w++) {
        int line_val = evaluate_line(board, WIN_LINES[w], ai_cell, human_cell);
        score += (int8_t)line_val;
    }

    /* 3. 位置权重 */
    /* 中心位置(索引4) */
    if (board[4] == ai_cell)    score += 3;
    if (board[4] == human_cell) score -= 3;

    /* 四角(索引0,2,6,8) */
    const uint8_t corners[4] = {0, 2, 6, 8};
    for (uint8_t i = 0; i < 4; i++) {
        if (board[corners[i]] == ai_cell)    score += 2;
        if (board[corners[i]] == human_cell) score -= 2;
    }

    return score;
}

/**
 * @brief  打印棋盘到 OLED
 * @note   显示在第 5~7 行，每行 3 格
 *         黑棋=● 白棋=○ 空=·
 */
void AI_PrintBoard(const uint8_t board[9])
{
    static const char symbols[] = {
        '.',   /* 0x00 = 空 */
        'O',   /* 0x01 = 人方(白) */
        '?',   /* 0x02 = 未使用 */ 
        'X',   /* 0x03 = 机械臂(黑) */
    };

    for (uint8_t row = 0; row < 3; row++) {
        char line[12];
        uint8_t pos = 0;
        for (uint8_t col = 0; col < 3; col++) {
            uint8_t idx = row * 3 + col;
            uint8_t val = board[idx];
            line[pos++] = ' ';
            line[pos++] = (val <= 0x03) ? symbols[val] : '?';
        }
        line[pos] = '\0';
        OLED_Printf(5 + row, 0, "%s", line);
    }
}

/* ============================================================
 *  内部函数实现
 * ============================================================ */

/**
 * @brief  Minimax 算法（带 Alpha-Beta 剪枝）
 *
 * @param  board      当前棋盘
 * @param  depth      搜索深度（0=根节点）
 * @param  is_max     1=AI走子(极大化), 0=人方走子(极小化)
 * @param  alpha      Alpha 下界
 * @param  beta       Beta 上界
 * @param  ai_cell    AI 棋子值
 * @param  human_cell 人方棋子值
 * @return 局面评分（AI 视角）
 *
 * 评分约定：
 *   +100 - depth : AI 获胜（越浅越好，鼓励速胜）
 *   -100 + depth : 人方获胜（越深越好，拖延败局）
 *   0            : 平局
 */
static int minimax(uint8_t board[9], uint8_t depth, uint8_t is_max,
                    int alpha, int beta, uint8_t ai_cell, uint8_t human_cell)
{
    /* ---- 终局判定 ---- */
    int winner = check_winner(board, ai_cell, human_cell);
    if (winner == 1)  return  100 - (int)depth;   /* AI 胜 */
    if (winner == -1) return -100 + (int)depth;   /* 人方胜 */
    if (is_board_full(board)) return 0;           /* 平局 */

    /* ---- 递归搜索 ---- */
    if (is_max) {
        /* AI 走子 — 极大化 */
        int best = -1000;

        for (uint8_t i = 0; i < 9; i++) {
            if (board[i] != CELL_EMPTY) continue;

            board[i] = ai_cell;
            int val = minimax(board, depth + 1, 0, alpha, beta,
                              ai_cell, human_cell);
            board[i] = CELL_EMPTY;

            if (val > best) best = val;
            if (best > alpha) alpha = best;
            if (beta <= alpha) break;   /* Beta 剪枝 */
        }
        return best;

    } else {
        /* 人方走子 — 极小化（假设人方最优应对） */
        int best = 1000;

        for (uint8_t i = 0; i < 9; i++) {
            if (board[i] != CELL_EMPTY) continue;

            board[i] = human_cell;
            int val = minimax(board, depth + 1, 1, alpha, beta,
                              ai_cell, human_cell);
            board[i] = CELL_EMPTY;

            if (val < best) best = val;
            if (best < beta) beta = best;
            if (beta <= alpha) break;   /* Alpha 剪枝 */
        }
        return best;
    }
}

/**
 * @brief  检查是否有获胜方
 * @return 1=AI胜, -1=人方胜, 0=无人获胜
 */
static int check_winner(const uint8_t board[9], uint8_t ai_cell, uint8_t human_cell)
{
    for (uint8_t w = 0; w < 8; w++) {
        uint8_t a = board[WIN_LINES[w][0]];
        uint8_t b = board[WIN_LINES[w][1]];
        uint8_t c = board[WIN_LINES[w][2]];

        if (a != CELL_EMPTY && a == b && b == c) {
            if (a == ai_cell)    return 1;
            if (a == human_cell) return -1;
        }
    }
    return 0;
}

/**
 * @brief  评估一条线的潜力
 *
 *  评分: 仅含 AI 棋子 → +1 每子; 仅含人方棋子 → -1 每子
 *        混合线（双方都有棋子）→ 0（已堵死）
 *
 *  例如: AI-AI-空 → AI 2子 = +2（有潜力成三）
 *        人-空-空 → 人 1子 = -1
 *        AI-人-空 → 混合 = 0（双方都堵死了这条线）
 */
static int evaluate_line(const uint8_t board[9], const uint8_t line[3],
                         uint8_t ai_cell, uint8_t human_cell)
{
    uint8_t ai_count    = 0;
    uint8_t human_count = 0;

    for (uint8_t i = 0; i < 3; i++) {
        uint8_t cell = board[line[i]];
        if (cell == ai_cell)    ai_count++;
        if (cell == human_cell) human_count++;
    }

    /* 混合线 — 双方都无法通过这条线取胜 */
    if (ai_count > 0 && human_count > 0) return 0;

    /* 纯 AI 线 — 1子=+1, 2子=+10（有立即获胜威胁）, 3子=已在check_winner处理 */
    if (ai_count > 0 && human_count == 0) {
        return (ai_count == 2) ? 10 : 1;
    }

    /* 纯人方线 */
    if (human_count > 0 && ai_count == 0) {
        return (human_count == 2) ? -10 : -1;
    }

    return 0;  /* 空线 */
}

/**
 * @brief  棋盘是否已满
 */
static int is_board_full(const uint8_t board[9])
{
    for (uint8_t i = 0; i < 9; i++) {
        if (board[i] == CELL_EMPTY) return 0;
    }
    return 1;
}

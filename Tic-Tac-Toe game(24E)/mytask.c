#include "mytask.h"
#include "ServoBus.h"
#include "tic_tac_toe_ai.h"

Flag_TypedefInit Flag;
Pram_TypedefInit Param;
volatile int step;
static uint8_t sPlaceStep = 0;   /* place_piece 状态机步骤 */

/* ====== 舵机超时重试（防止通信丢帧导致状态机卡死） ====== */
static uint16_t sPP_Timeout = 0;   /* place_piece 舵机等待超时计数 */
static uint8_t  sPP_Retry   = 0;   /* place_piece 舵机重试次数 */
static uint16_t sT1_Timeout = 0;   /* task1 舵机等待超时计数 */
static uint8_t  sT1_Retry   = 0;   /* task1 舵机重试次数 */

/* 超时 ≈ 300次主循环 × ~10ms = ~3秒，动作组一般 1~2秒完成 */
#define SERVO_TIMEOUT_MAX  300
#define SERVO_RETRY_MAX    3

/* 棋盘位置 → 动作组号（pan=1 时偏移 +30 适配旋转棋盘） */
static uint8_t BoardAction(uint8_t square)
{
    return square + (Flag.pan ? 30 : 0);
}

/* ====== ServoBus 状态标志（ISR 中置位，主循环查询） ====== */
volatile uint8_t  gServoRunning   = 0;   /* 动作组是否在运行 */
volatile uint8_t  gServoGroupId   = 0;   /* 当前动作组编号 */
volatile uint16_t gServoRunCount  = 0;   /* 运行次数 */
volatile uint8_t  gServoCompleted = 0;   /* 动作组是否执行完成 */

/* ====== ServoBus 回调（ISR 上下文，仅置标志位） ====== */
void OnActionRun(uint8_t groupNum, uint16_t runCount)
{
    gServoRunning  = 1;
    gServoCompleted = 0;
    gServoGroupId  = groupNum;
    gServoRunCount = runCount;
}

void OnActionStop(void)
{
    gServoRunning  = 0;
    gServoCompleted = 0;
}

void OnActionComplete(uint8_t groupNum, uint16_t runCount)
{
    gServoRunning  = 0;
    gServoCompleted = 1;
    gServoGroupId  = groupNum;
    gServoRunCount = runCount;
}

void task1(void)
{
    switch (step)
    {
        case 0:
            sT1_Retry = 0;
            sT1_Timeout = 0;
            ServoBus_ActionGroupRun(10+Param.Key2num, 1);   // 启动1号动作组，运行1次
            step = 1;
            break;
        case 1:
            if (gServoCompleted)               // 等待动作组11执行完成
            {
                DL_GPIO_setPins(JDQ_PORT, JDQ_NO_PIN);   // 电磁铁吸棋子
                Param.TimeCount = 0;
                Flag.JDQ = 1;
                step = 11;                     // 进子状态，只轮询不重设
            }
            else if (++sT1_Timeout >= SERVO_TIMEOUT_MAX)  /* 超时重试 */
            {
                sT1_Timeout = 0;
                if (++sT1_Retry <= SERVO_RETRY_MAX)
                    step = 0;                  /* 重发动作组 */
                else
                    { sT1_Retry = 0; step = 11; }  /* 放弃重试，继续吸棋子 */
            }
            break;

        case 11:                               // 等吸棋子延时结束
            if (Flag.JDQ == 0)                 // Timer ISR 0.2s 后清零
            {
                step = 2;
            }
            break;

        case 2:
            sT1_Retry = 0;
            sT1_Timeout = 0;
            ServoBus_ActionGroupRun(5, 1);   // 启动5号动作组，运行1次
            step = 3;
            break;

        case 3:
            if (gServoCompleted)               // 等待动作组5执行完成
            {
                DL_GPIO_clearPins(JDQ_PORT, JDQ_NO_PIN);  // 落棋子
                Param.TimeCount = 0;
                Flag.JDQ = 1;
                step = 31;                     // 进子状态，只轮询不重设
            }
            else if (++sT1_Timeout >= SERVO_TIMEOUT_MAX)
            {
                sT1_Timeout = 0;
                if (++sT1_Retry <= SERVO_RETRY_MAX)
                    step = 2;                  /* 重发动作组 */
                else
                    { sT1_Retry = 0; step = 31; }  /* 放弃重试，继续落棋子 */
            }
            break;

        case 31:                               // 等落棋子延时结束
            if (Flag.JDQ == 0)
            {
                step = 4;
            }
            break;
        case 4:
            sT1_Timeout = 0;
            /* sT1_Retry 由 case 5 管理，此处不重置 */
            ServoBus_ActionGroupRun(0, 1);   // 启动0号动作组，运行1次（归中）
            step = 5;
            break;
        case 5:
            if (gServoCompleted)               // 等待动作组执行完成
            {
                sT1_Retry = 0;
                step = 6;
            }
            else if (++sT1_Timeout >= SERVO_TIMEOUT_MAX)  /* 超时重试归中 */
            {
                sT1_Timeout = 0;
                if (++sT1_Retry <= SERVO_RETRY_MAX)
                    step = 4;                  /* 重发归中指令 */
                else
                    { sT1_Retry = 0; step = 6; }  /* 重试耗尽，放弃 */
            }
            break;
    }
}
/*
 * task2: 循环落子任务
 * 根据按键3(Key2num=棋子)和按键4(Key3num=方格)的值执行落子，
 * 完成后持续监控按键变化，一旦改变就重新执行。
 */
void task2(void)
{
    static uint8_t sLastPiece  = 0;   /* 上次落子的棋子号 1~10 */
    static uint8_t sLastSquare = 0;   /* 上次落子的方格号 1~9  */

    if (sPlaceStep == 6)              /* 落子已完成 */
    {
        if (Param.Key2num != sLastPiece || Param.Key3num != sLastSquare)
        {
            sPlaceStep = 0;           /* 按键值变了，复位状态机，触发新一轮 */
        }
        /* 没变则什么都不做，停在6等待 */
    }
    else if (sPlaceStep == 0)         /* 空闲/新一轮启动 */
    {
        sLastPiece  = Param.Key2num;  /* 记录本轮参数，用于后续变化检测 */
        sLastSquare = Param.Key3num;
        place_piece(Param.Key2num, Param.Key3num, 0);
    }
    else                              /* sPlaceStep = 1~5, 11, 31: 落子进行中 */
    {
        place_piece(Param.Key2num, Param.Key3num, 0);
    }
}


/*
 * task3: 循环落子任务（棋盘旋转45°）
 * 根据按键3(Key2num=棋子)和按键4(Key3num=方格)的值执行落子，
 * 方格1~9对应动作组31~39（squareOffset=30），
 * 完成后持续监控按键变化，一旦改变就重新执行。
 */
void task3(void)
{
    static uint8_t sLastPiece  = 0;   /* 上次落子的棋子号 1~10 */
    static uint8_t sLastSquare = 0;   /* 上次落子的方格号 1~9  */

    if (sPlaceStep == 6)              /* 落子已完成 */
    {
        if (Param.Key2num != sLastPiece || Param.Key3num != sLastSquare)
        {
            sPlaceStep = 0;           /* 按键值变了，复位状态机，触发新一轮 */
        }
        /* 没变则什么都不做，停在6等待 */
    }
    else if (sPlaceStep == 0)         /* 空闲/新一轮启动 */
    {
        sLastPiece  = Param.Key2num;  /* 记录本轮参数，用于后续变化检测 */
        sLastSquare = Param.Key3num;
        place_piece(Param.Key2num, Param.Key3num, 30);  /* offset=30 → 动作组31~39 */
    }
    else                              /* sPlaceStep = 1~5, 11, 31: 落子进行中 */
    {
        place_piece(Param.Key2num, Param.Key3num, 30);
    }
}

/*
 * task4: 井字棋 AI 先手对弈
 *   装置执黑棋先行，第1步方格由串口屏 CC 04 XX YY DD 设定
 *   人执白棋应对，若第1步白棋有误，装置能获胜
 *
 *   对弈流程:
 *     开局: CC 04 XX YY DD → 机械臂放黑棋 → 等人放白棋
 *     回合: 人按屏幕 → EE 44 FF → K230拍照 → 读棋盘 → AI计算 → 机械臂放黑棋
 *     循环直到游戏结束
 */
void task4(void)
{
    static uint8_t  sT4_Step        = 0;
    static uint8_t  sT4_StartPiece  = 0;   /* 首步黑棋号 (1~5) */
    static uint8_t  sT4_StartSquare = 0;   /* 首步方格号 (1~9) */
    static uint8_t  sT4_Board[9];          /* 当前棋盘模型 */
    static uint8_t  sT4_LastBoard[9];      /* 上轮棋盘快照 */
    static uint16_t sT4_UsedMask   = 0;    /* 黑棋使用位掩码 (bits 0~4) */
    static uint8_t  sT4_GameOver   = 0;    /* 游戏结果 */
    static uint8_t  sT4_AIPiece    = 0;    /* AI 选中的棋子 */
    static uint8_t  sT4_AIPos      = 0;    /* AI 选中的棋盘位置 */
    static uint8_t  sT4_LastAIPos  = 0;    /* AI 上次落子位置 A（挪动检测） */
    static uint8_t  sT4_MoveBackStep = 0;  /* 移回操作子步骤 (0~3) */
    static uint8_t  sT4_MoveBackFrom = 0;  /* 位置 B（棋子被挪到哪） */
    static uint8_t  sT4_HasFrame   = 0;    /* 是否已收到过 K230 帧 */
    static uint16_t sT4_MoveTimeout = 0;   /* 移回操作超时计数 */
    static uint8_t  sT4_MoveRetry  = 0;    /* 移回操作重试次数 */

    uint8_t i;
    uint8_t humanMoved;

    switch (sT4_Step)
    {
    /* ================================================================
     * 状态 0: INIT — 保存首步参数，启动第一次落子
     * ================================================================ */
    case 0:
        sT4_StartPiece  = Param.Key2num;   /* 黑棋 1~5 */
        sT4_StartSquare = Param.Key3num;   /* 方格 1~9  */

        /* 初始化棋盘和棋子掩码 */
        for (i = 0; i < 9; i++) {
            sT4_Board[i]     = CELL_EMPTY;
            sT4_LastBoard[i] = CELL_EMPTY;
        }
        sT4_UsedMask = 0;
        sT4_GameOver = GAME_ONGOING;
        sT4_LastAIPos  = sT4_StartSquare;
        sT4_HasFrame   = 0;

        /* 标记首步黑棋已使用 */
        if (sT4_StartPiece >= 1 && sT4_StartPiece <= 5) {
            sT4_UsedMask |= (uint16_t)(1 << (sT4_StartPiece - 1));
        }

        /* 乐观更新棋盘（K230 后续会确认） */
        sT4_Board[sT4_StartSquare - 1] = CELL_AI_BLACK;

        /* 启动落子 */
        sPlaceStep = 0;
        place_piece(sT4_StartPiece, sT4_StartSquare, Flag.pan ? 30 : 0);
        sT4_Step = 1;
        break;

    /* ================================================================
     * 状态 1: WAIT_FIRST — 等待首步落子完成
     * ================================================================ */
    case 1:
        if (sPlaceStep != 6) {
            place_piece(sT4_StartPiece, sT4_StartSquare, Flag.pan ? 30 : 0);
        } else {
            /* 落子完成，通知串口屏棋盘位置 */
            DL_UART_Main_transmitData(UART2, sT4_StartSquare);
            while (DL_UART_Main_isBusy(UART2) == true);
            /* 同步快照作为下一轮对比基准 */
            for (i = 0; i < 9; i++) sT4_LastBoard[i] = sT4_Board[i];
            sT4_HasFrame = 0;
            gK230_NewFrame = 0;   /* 清除旧标志 */
            sT4_Step = 2;         /* 等待串口屏 EE 44 FF 触发 K230 拍照 */
        }
        break;

    /* ================================================================
     * 状态 2: WAIT_K230 — 等待 K230 棋盘数据（仅由串口屏 EE 44 FF 按键触发）
     * ================================================================ */
    case 2:
        /* 检测重启：串口屏发来新的 CC 04 参数 */
        if (Param.Key2num != sT4_StartPiece ||
            Param.Key3num != sT4_StartSquare) {
            sT4_Step = 0;
            break;
        }

        if (gK230_NewFrame) {
            gK230_NewFrame = 0;

            /* 从 K230 同步棋盘状态 */
            for (i = 0; i < 9; i++) {
                sT4_Board[i] = gK230_BoardData[i];
            }

            /* 调试：OLED 第4行显示 K230 原始数据 (0=空 1=白 3=黑) */
            OLED_Printf(4, 0, " K230:%d%d%d %d%d%d %d%d%d",
                gK230_BoardData[0], gK230_BoardData[1], gK230_BoardData[2],
                gK230_BoardData[3], gK230_BoardData[4], gK230_BoardData[5],
                gK230_BoardData[6], gK230_BoardData[7], gK230_BoardData[8]);

            sT4_HasFrame = 1;  /* 标记已收到过 K230 帧 */

            /* 检测人类是否落了白棋 */
            humanMoved = 0;
            for (i = 0; i < 9; i++) {
                if (sT4_LastBoard[i] != sT4_Board[i] &&
                    sT4_Board[i] == CELL_HUMAN) {
                    humanMoved = 1;
                }
            }

            if (humanMoved) {
                /* === 分支1: 人落了棋 → 正常 AI 应对 === */
                for (i = 0; i < 9; i++) {
                    sT4_LastBoard[i] = sT4_Board[i];
                }

                AI_PrintBoard(sT4_Board);

                sT4_GameOver = AI_CheckGameOver(sT4_Board);
                if (sT4_GameOver != GAME_ONGOING) {
                    sT4_Step = 10;   /* 游戏结束 */
                } else {
                    sT4_Step = 3;    /* AI 计算回应 */
                }
            } else {
                /* === 人没落棋 → 检查 AI 棋子是否被挪动 === */
                uint8_t aiMoved  = 0;
                uint8_t moveToPos = 0;

                if (sT4_LastAIPos > 0 &&
                    sT4_Board[sT4_LastAIPos - 1] != CELL_AI_BLACK) {
                    /* 位置 A 不再有 AI 棋子 → 被挪走了，找新位置 B */
                    for (i = 0; i < 9; i++) {
                        if (sT4_Board[i] == CELL_AI_BLACK &&
                            sT4_LastBoard[i] != CELL_AI_BLACK) {
                            moveToPos = i + 1;
                            aiMoved = 1;
                            break;
                        }
                    }
                }

                if (aiMoved) {
                    /* === 分支2: AI 棋子被挪动 → 移回原位 === */
                    sT4_MoveBackFrom = moveToPos;
                    sT4_MoveBackStep = 0;
                    sT4_MoveTimeout = 0;
                    sT4_MoveRetry  = 0;
                    sT4_Step = 20;
                }
                /* === 分支3: 都没变 → 忽略，继续等下一帧 === */
            }
        }
        break;

    /* ================================================================
     * 状态 3: PROCESS — AI 计算最优应手并启动落子
     * ================================================================ */
    case 3:
        {
            /* 复制棋盘给 AI（Minimax 搜索会修改棋盘） */
            uint8_t aiBoard[9];
            for (i = 0; i < 9; i++) aiBoard[i] = sT4_Board[i];

            sT4_AIPos   = AI_FindBestMove(aiBoard, AI_COLOR_BLACK);
            sT4_AIPiece = AI_GetAvailablePiece(&sT4_UsedMask, AI_COLOR_BLACK);

            if (sT4_AIPos == 0 || sT4_AIPiece == 0) {
                /* 无合法走法（不应在游戏中发生） */
                sT4_GameOver = GAME_DRAW;
                sT4_Step = 10;
            } else {
                sPlaceStep = 0;
                place_piece(sT4_AIPiece, sT4_AIPos, Flag.pan ? 30 : 0);
                /* 乐观更新棋盘 */
                sT4_Board[sT4_AIPos - 1] = CELL_AI_BLACK;
                sT4_LastAIPos = sT4_AIPos;  /* 记录 AI 落子位置 A */
                sT4_Step = 4;
            }
        }
        break;

    /* ================================================================
     * 状态 4: WAIT_AI — 等待 AI 落子完成
     * ================================================================ */
    case 4:
        if (sPlaceStep != 6) {
            place_piece(sT4_AIPiece, sT4_AIPos, Flag.pan ? 30 : 0);
        } else {
            /* 落子完成，通知串口屏棋盘位置 */
            DL_UART_Main_transmitData(UART2, sT4_AIPos);
            while (DL_UART_Main_isBusy(UART2) == true);
            /* 同步快照作为下一轮对比基准 */
            for (i = 0; i < 9; i++) sT4_LastBoard[i] = sT4_Board[i];
            sT4_HasFrame = 0;
            gK230_NewFrame = 0;   /* 清除旧标志 */
            sT4_Step = 2;         /* 回到等待人类回合（K230拍照仅由串口屏EE 44 FF触发） */
        }
        break;

    /* ================================================================
     * 状态 20: MOVE_BACK — AI 棋子被挪动后移回原位
     *   去位置 B → 吸棋 → 回位置 A → 放棋 → 归中
     *   完成后回到 State 2 等待下一轮
     * ================================================================ */
    case 20:
        switch (sT4_MoveBackStep)
        {
        case 0:  /* 启动：去位置 B 取棋子 */
            sT4_MoveTimeout = 0;
            sT4_MoveRetry  = 0;
            ServoBus_ActionGroupRun(BoardAction(sT4_MoveBackFrom), 1);
            sT4_MoveBackStep = 1;
            break;

        case 1:  /* 等待到达 B */
            if (gServoCompleted) {
                DL_GPIO_setPins(JDQ_PORT, JDQ_NO_PIN);  /* 吸棋子 */
                Param.TimeCount = 0;
                Flag.JDQ = 1;
                sT4_MoveBackStep = 11;
            } else if (++sT4_MoveTimeout >= SERVO_TIMEOUT_MAX) {
                sT4_MoveTimeout = 0;
                if (++sT4_MoveRetry <= SERVO_RETRY_MAX)
                    sT4_MoveBackStep = 0;  /* 重发 */
                else
                    { sT4_MoveRetry = 0; sT4_MoveBackStep = 11; }  /* 放弃 */
            }
            break;

        case 11:  /* 等吸棋子延时结束 */
            if (Flag.JDQ == 0) {
                sT4_MoveBackStep = 2;
            }
            break;

        case 2:  /* 去位置 A 放棋子 */
            sT4_MoveTimeout = 0;
            ServoBus_ActionGroupRun(BoardAction(sT4_LastAIPos), 1);
            sT4_MoveBackStep = 3;
            break;

        case 3:  /* 等待到达 A */
            if (gServoCompleted) {
                DL_GPIO_clearPins(JDQ_PORT, JDQ_NO_PIN);  /* 放棋子 */
                Param.TimeCount = 0;
                Flag.JDQ = 1;
                sT4_MoveBackStep = 31;
            } else if (++sT4_MoveTimeout >= SERVO_TIMEOUT_MAX) {
                sT4_MoveTimeout = 0;
                if (++sT4_MoveRetry <= SERVO_RETRY_MAX)
                    sT4_MoveBackStep = 2;  /* 重发 */
                else
                    { sT4_MoveRetry = 0; sT4_MoveBackStep = 31; }  /* 放弃 */
            }
            break;

        case 31:  /* 等放棋子延时结束 */
            if (Flag.JDQ == 0) {
                sT4_MoveBackStep = 4;
            }
            break;

        case 4:  /* 归中 */
            sT4_MoveTimeout = 0;
            ServoBus_ActionGroupRun(0, 1);
            sT4_MoveBackStep = 5;
            break;

        case 5:  /* 等待归中完成 */
            if (gServoCompleted) {
                sT4_MoveRetry = 0;
                /* 更新棋盘模型：棋子已从 B 移回 A */
                sT4_Board[sT4_MoveBackFrom - 1] = CELL_EMPTY;
                sT4_Board[sT4_LastAIPos - 1] = CELL_AI_BLACK;
                for (i = 0; i < 9; i++) sT4_LastBoard[i] = sT4_Board[i];
                gK230_NewFrame = 0;
                sT4_Step = 2;
            } else if (++sT4_MoveTimeout >= SERVO_TIMEOUT_MAX) {
                sT4_MoveTimeout = 0;
                if (++sT4_MoveRetry <= SERVO_RETRY_MAX)
                    sT4_MoveBackStep = 4;  /* 重发 */
                else
                    { sT4_MoveRetry = 0; sT4_Step = 2; }
            }
            break;

        default:
            sT4_MoveBackStep = 0;
            sT4_Step = 2;
            break;
        }
        break;

    /* ================================================================
     * 状态 10: GAME_OVER — 显示结果，等待新一局
     * ================================================================ */
    case 10:
        /* 检测重启：串口屏发来新的 CC 04 参数 */
        if (Param.Key2num != sT4_StartPiece ||
            Param.Key3num != sT4_StartSquare) {
            sT4_Step = 0;
            break;
        }

        /* OLED 第4行显示游戏结果 */
        if (sT4_GameOver == GAME_AI_WIN) {
            OLED_Printf(4, 0, "    AI Wins!   ");
        } else if (sT4_GameOver == GAME_HUMAN_WIN) {
            OLED_Printf(4, 0, "    Human Wins!   ");
        } else {
            OLED_Printf(4, 0, "    Draw!   ");
        }
        AI_PrintBoard(sT4_Board);
        break;

    default:
        sT4_Step = 0;
        break;
    }
}

/*
 * task5: 井字棋 人先手对弈
 *   人执黑棋先行，AI 执白棋后手
 *
 *   对弈流程:
 *     开局: CC 05 DD → 初始化棋盘，等人放黑棋
 *     回合: 人放黑棋 → 按屏幕 → EE 55 FF → K230拍照 → 读棋盘 → AI计算白棋 → 机械臂落子
 *     循环直到游戏结束
 *
 *   K230 按角色发值（知道当前是 task5）: 0x03=AI棋子, 0x01=人棋子
 *   与 task4 的核心差异:
 *     - 人执黑棋，AI执白棋（角色反转）
 *     - AI_FindBestMove 用 AI_COLOR_BLACK（棋盘值 0x03=AI）
 *     - AI_GetAvailablePiece 用 AI_COLOR_WHITE（取白棋 6~10 号）
 *     - 拍照由串口屏 EE 55 FF 触发（非 MCU 自主触发）
 */
void task5(void)
{
    static uint8_t  sT5_Step        = 0;
    static uint8_t  sT5_Board[9];          /* 当前棋盘模型 */
    static uint8_t  sT5_LastBoard[9];      /* 上轮棋盘快照 */
    static uint16_t sT5_UsedMask   = 0;    /* 白棋使用位掩码 (bits 5~9) */
    static uint8_t  sT5_GameOver   = 0;    /* 游戏结果 */
    static uint8_t  sT5_AIPiece    = 0;    /* AI 选中的棋子 (6~10) */
    static uint8_t  sT5_AIPos      = 0;    /* AI 选中的棋盘位置 */
    static uint8_t  sT5_LastAIPos  = 0;    /* AI 上次落子位置 A（挪动检测） */
    static uint8_t  sT5_MoveBackStep = 0;  /* 移回操作子步骤 (0~3) */
    static uint8_t  sT5_MoveBackFrom = 0;  /* 位置 B（棋子被挪到哪） */
    static uint8_t  sT5_HasFrame   = 0;    /* 是否已收到过 K230 帧 */
    static uint16_t sT5_MoveTimeout = 0;   /* 移回操作超时计数 */
    static uint8_t  sT5_MoveRetry  = 0;    /* 移回操作重试次数 */

    uint8_t i;
    uint8_t humanMoved;

    switch (sT5_Step)
    {
    /* ================================================================
     * 状态 0: INIT — 初始化棋盘，等待人类首次落黑棋
     * ================================================================ */
    case 0:
        /* 初始化棋盘和棋子掩码 */
        for (i = 0; i < 9; i++) {
            sT5_Board[i]     = CELL_EMPTY;
            sT5_LastBoard[i] = CELL_EMPTY;
        }
        sT5_UsedMask = 0;
        sT5_GameOver = GAME_ONGOING;
        sT5_LastAIPos = 0;   /* AI 尚未下棋 */
        sT5_HasFrame  = 0;
        /* 不清 gK230_NewFrame: K230可能在状态0之前就返回了数据 */
        sT5_Step = 1;
        break;

    /* ================================================================
     * 状态 1: WAIT_HUMAN — 等待人类落黑棋 + 按串口屏触发 EE 55 FF
     *          EE 55 FF → UART.c 发 0x05 给 K230 → 拍照 → AA 帧 → gK230_NewFrame
     * ================================================================ */
    case 1:
        if (gK230_NewFrame) {
            gK230_NewFrame = 0;

            /* 从 K230 同步棋盘状态 */
            for (i = 0; i < 9; i++) {
                sT5_Board[i] = gK230_BoardData[i];
            }

            /* 调试：OLED 第4行显示 K230 原始数据 (0=空 1=人 3=AI) */
            OLED_Printf(4, 0, "K230:%d%d%d %d%d%d %d%d%d",
                gK230_BoardData[0], gK230_BoardData[1], gK230_BoardData[2],
                gK230_BoardData[3], gK230_BoardData[4], gK230_BoardData[5],
                gK230_BoardData[6], gK230_BoardData[7], gK230_BoardData[8]);

            sT5_HasFrame = 1;  /* 标记已收到过 K230 帧 */

            /* 检测人类是否落了黑棋（K230 按角色发值: 0x01=人, 0x03=AI） */
            humanMoved = 0;
            for (i = 0; i < 9; i++) {
                if (sT5_LastBoard[i] != sT5_Board[i] &&
                    sT5_Board[i] == CELL_HUMAN) {
                    humanMoved = 1;
                }
            }

            if (humanMoved) {
                /* === 分支1: 人落了棋 → 正常 AI 应对 === */
                for (i = 0; i < 9; i++) {
                    sT5_LastBoard[i] = sT5_Board[i];
                }

                AI_PrintBoard(sT5_Board);

                /* 检查游戏是否结束（K230 按角色发值: 0x03=AI, 0x01=人，无需反转） */
                sT5_GameOver = AI_CheckGameOver(sT5_Board);
                if (sT5_GameOver != GAME_ONGOING) {
                    sT5_Step = 10;   /* 游戏结束 */
                } else {
                    sT5_Step = 2;    /* AI 计算回应 */
                }
            } else if (sT5_LastAIPos > 0) {
                /* === 人没落棋 → 检查 AI 棋子是否被挪动 === */
                /* 仅当 AI 已下过棋时才检测（LastAIPos > 0） */
                uint8_t aiMoved  = 0;
                uint8_t moveToPos = 0;

                if (sT5_Board[sT5_LastAIPos - 1] != CELL_AI_BLACK) {
                    /* 位置 A 不再有 AI 棋子 → 被挪走了，找新位置 B */
                    for (i = 0; i < 9; i++) {
                        if (sT5_Board[i] == CELL_AI_BLACK &&
                            sT5_LastBoard[i] != CELL_AI_BLACK) {
                            moveToPos = i + 1;
                            aiMoved = 1;
                            break;
                        }
                    }
                }

                if (aiMoved) {
                    /* === 分支2: AI 棋子被挪动 → 移回原位 === */
                    sT5_MoveBackFrom = moveToPos;
                    sT5_MoveBackStep = 0;
                    sT5_MoveTimeout = 0;
                    sT5_MoveRetry  = 0;
                    sT5_Step = 20;
                }
                /* === 分支3: 都没变 → 忽略，继续等下一帧 === */
            }
            /* LastAIPos==0 表示 AI 还没下过棋，只可能是人第一次落棋；
             * 若 humanMoved==0 说明人第一次没下棋，忽略继续等 */
        }
        break;

    /* ================================================================
     * 状态 2: AI_MOVE — AI 计算白棋最优应手并启动落子
     * ================================================================ */
    case 2:
        {
            /* 复制棋盘给 AI（Minimax 搜索会修改棋盘） */
            uint8_t aiBoard[9];
            for (i = 0; i < 9; i++) aiBoard[i] = sT5_Board[i];

            /* AI_COLOR_BLACK: K230 发 0x03=AI 棋子 → ai_cell=CELL_AI_BLACK */
            sT5_AIPos   = AI_FindBestMove(aiBoard, AI_COLOR_BLACK);
            /* AI_COLOR_WHITE: AI 执白需取白棋 6~10 号，仅影响棋子编号 */
            sT5_AIPiece = AI_GetAvailablePiece(&sT5_UsedMask, AI_COLOR_WHITE);

            if (sT5_AIPos == 0 || sT5_AIPiece == 0) {
                /* 无合法走法（不应在游戏中发生） */
                sT5_GameOver = GAME_DRAW;
                sT5_Step = 10;
            } else {
                sPlaceStep = 0;
                place_piece(sT5_AIPiece, sT5_AIPos, Flag.pan ? 30 : 0);
                /* 乐观更新棋盘：AI 棋子 K230 发 0x03 = CELL_AI_BLACK */
                sT5_Board[sT5_AIPos - 1] = CELL_AI_BLACK;
                sT5_LastAIPos = sT5_AIPos;  /* 记录 AI 落子位置 A */
                sT5_Step = 3;
            }
        }
        break;

    /* ================================================================
     * 状态 3: WAIT_AI_DONE — 等待 AI 落子完成，准备下一轮
     * ================================================================ */
    case 3:
        if (sPlaceStep != 6) {
            place_piece(sT5_AIPiece, sT5_AIPos, Flag.pan ? 30 : 0);
        } else {
            /* 落子完成，通知串口屏 AI 的落子位置 */
            DL_UART_Main_transmitData(UART2, sT5_AIPos);
            while (DL_UART_Main_isBusy(UART2) == true);

            /* 更新快照（AI 落子后），供下一轮检测人类落子 */
            for (i = 0; i < 9; i++) {
                sT5_LastBoard[i] = sT5_Board[i];
            }

            AI_PrintBoard(sT5_Board);

            /* 检查 AI 是否获胜（0x03三连=GAME_AI_WIN=AI胜） */
            sT5_GameOver = AI_CheckGameOver(sT5_Board);
            if (sT5_GameOver != GAME_ONGOING) {
                sT5_Step = 10;
            } else {
                /* 清除旧标志，等待人类下一轮 EE 55 FF */
                gK230_NewFrame = 0;
                sT5_Step = 1;
            }
        }
        break;

    /* ================================================================
     * 状态 20: MOVE_BACK — AI 棋子被挪动后移回原位
     *   去位置 B → 吸棋 → 回位置 A → 放棋 → 归中
     *   完成后回到 State 1 等待下一轮
     * ================================================================ */
    case 20:
        switch (sT5_MoveBackStep)
        {
        case 0:  /* 启动：去位置 B 取棋子 */
            sT5_MoveTimeout = 0;
            sT5_MoveRetry  = 0;
            ServoBus_ActionGroupRun(BoardAction(sT5_MoveBackFrom), 1);
            sT5_MoveBackStep = 1;
            break;

        case 1:  /* 等待到达 B */
            if (gServoCompleted) {
                DL_GPIO_setPins(JDQ_PORT, JDQ_NO_PIN);  /* 吸棋子 */
                Param.TimeCount = 0;
                Flag.JDQ = 1;
                sT5_MoveBackStep = 11;
            } else if (++sT5_MoveTimeout >= SERVO_TIMEOUT_MAX) {
                sT5_MoveTimeout = 0;
                if (++sT5_MoveRetry <= SERVO_RETRY_MAX)
                    sT5_MoveBackStep = 0;  /* 重发 */
                else
                    { sT5_MoveRetry = 0; sT5_MoveBackStep = 11; }  /* 放弃 */
            }
            break;

        case 11:  /* 等吸棋子延时结束 */
            if (Flag.JDQ == 0) {
                sT5_MoveBackStep = 2;
            }
            break;

        case 2:  /* 去位置 A 放棋子 */
            sT5_MoveTimeout = 0;
            ServoBus_ActionGroupRun(BoardAction(sT5_LastAIPos), 1);
            sT5_MoveBackStep = 3;
            break;

        case 3:  /* 等待到达 A */
            if (gServoCompleted) {
                DL_GPIO_clearPins(JDQ_PORT, JDQ_NO_PIN);  /* 放棋子 */
                Param.TimeCount = 0;
                Flag.JDQ = 1;
                sT5_MoveBackStep = 31;
            } else if (++sT5_MoveTimeout >= SERVO_TIMEOUT_MAX) {
                sT5_MoveTimeout = 0;
                if (++sT5_MoveRetry <= SERVO_RETRY_MAX)
                    sT5_MoveBackStep = 2;  /* 重发 */
                else
                    { sT5_MoveRetry = 0; sT5_MoveBackStep = 31; }  /* 放弃 */
            }
            break;

        case 31:  /* 等放棋子延时结束 */
            if (Flag.JDQ == 0) {
                sT5_MoveBackStep = 4;
            }
            break;

        case 4:  /* 归中 */
            sT5_MoveTimeout = 0;
            ServoBus_ActionGroupRun(0, 1);
            sT5_MoveBackStep = 5;
            break;

        case 5:  /* 等待归中完成 */
            if (gServoCompleted) {
                sT5_MoveRetry = 0;
                /* 更新棋盘模型：棋子已从 B 移回 A */
                sT5_Board[sT5_MoveBackFrom - 1] = CELL_EMPTY;
                sT5_Board[sT5_LastAIPos - 1] = CELL_AI_BLACK;
                for (i = 0; i < 9; i++) sT5_LastBoard[i] = sT5_Board[i];
                gK230_NewFrame = 0;
                sT5_Step = 1;
            } else if (++sT5_MoveTimeout >= SERVO_TIMEOUT_MAX) {
                sT5_MoveTimeout = 0;
                if (++sT5_MoveRetry <= SERVO_RETRY_MAX)
                    sT5_MoveBackStep = 4;  /* 重发 */
                else
                    { sT5_MoveRetry = 0; sT5_Step = 1; }
            }
            break;

        default:
            sT5_MoveBackStep = 0;
            sT5_Step = 1;
            break;
        }
        break;

    /* ================================================================
     * 状态 10: GAME_OVER — 显示结果
     *           K230 按角色发值: 0x03=AI, 0x01=人
     *             GAME_AI_WIN   (0x03三连) → AI胜
     *             GAME_HUMAN_WIN(0x01三连) → 人胜
     * ================================================================ */
    case 10:
        if (sT5_GameOver == GAME_AI_WIN) {
            OLED_Printf(4, 0, "    AI Wins!   ");
        } else if (sT5_GameOver == GAME_HUMAN_WIN) {
            OLED_Printf(4, 0, "    You Win!   ");
        } else {
            OLED_Printf(4, 0, "    Draw!   ");
        }
        AI_PrintBoard(sT5_Board);
        break;

    default:
        sT5_Step = 0;
        break;
    }
}


/*
 * 通用落子函数：将任意棋子放到任意方格
 *   piece : 1~5=黑棋1~5 → 动作组11~15
 *           6~10=白棋1~5 → 动作组21~25
 *   square: 1~9 → 动作组1~9
 */
void place_piece(uint8_t piece, uint8_t square, uint8_t squareOffset)
{
    uint8_t pieceAction;
    uint8_t squareAction;

    /* 计算动作组号 */
    if (piece >= 1 && piece <= 5)
        pieceAction = 10 + piece;       /* 黑棋: 11~15 */
    else if (piece >= 6 && piece <= 10)
        pieceAction = 15 + piece;       /* 白棋: 21~25 */
    else
        return;                          /* 无效参数 */

    squareAction = square + squareOffset; /* 方格 + 偏移 */

    switch (sPlaceStep)
    {
        case 0:
            sPP_Retry = 0;
            sPP_Timeout = 0;
            ServoBus_ActionGroupRun(pieceAction, 1);   /* 移动到棋子位置 */
            sPlaceStep = 1;
            break;

        case 1:
            if (gServoCompleted)                        /* 等待到位 */
            {
                DL_GPIO_setPins(JDQ_PORT, JDQ_NO_PIN);  /* 电磁铁吸棋子 */
                Param.TimeCount = 0;
                Flag.JDQ = 1;
                sPlaceStep = 11;
            }
            else if (++sPP_Timeout >= SERVO_TIMEOUT_MAX)
            {
                sPP_Timeout = 0;
                if (++sPP_Retry <= SERVO_RETRY_MAX)
                    sPlaceStep = 0;                    /* 重发动作组 */
                else
                    { sPP_Retry = 0; sPlaceStep = 11; } /* 放弃重试 */
            }
            break;

        case 11:                                        /* 等吸棋子延时结束 */
            if (Flag.JDQ == 0)
            {
                sPlaceStep = 2;
            }
            break;

        case 2:
            sPP_Retry = 0;
            sPP_Timeout = 0;
            ServoBus_ActionGroupRun(squareAction, 1);   /* 移动到棋盘方格 */
            sPlaceStep = 3;
            break;

        case 3:
            if (gServoCompleted)                        /* 等待到位 */
            {
                DL_GPIO_clearPins(JDQ_PORT, JDQ_NO_PIN); /* 落棋子 */
                Param.TimeCount = 0;
                Flag.JDQ = 1;
                sPlaceStep = 31;
            }
            else if (++sPP_Timeout >= SERVO_TIMEOUT_MAX)
            {
                sPP_Timeout = 0;
                if (++sPP_Retry <= SERVO_RETRY_MAX)
                    sPlaceStep = 2;                    /* 重发动作组 */
                else
                    { sPP_Retry = 0; sPlaceStep = 31; } /* 放弃重试 */
            }
            break;

        case 31:                                        /* 等落棋子延时结束 */
            if (Flag.JDQ == 0)
            {
                sPlaceStep = 4;
            }
            break;

        case 4:
            sPP_Timeout = 0;
            /* sPP_Retry 由 case 5 管理，此处不重置 */
            ServoBus_ActionGroupRun(0, 1);              /* 归中 */
            sPlaceStep = 5;
            break;

        case 5:
            if (gServoCompleted)                        /* 等待归中完成 */
            {
                sPP_Retry = 0;
                sPlaceStep = 6;
            }
            else if (++sPP_Timeout >= SERVO_TIMEOUT_MAX)
            {
                sPP_Timeout = 0;
                if (++sPP_Retry <= SERVO_RETRY_MAX)
                    sPlaceStep = 4;                    /* 重发归中指令 */
                else
                    { sPP_Retry = 0; sPlaceStep = 6; }  /* 重试耗尽，放弃 */
            }
            break;

        default:
            break;
    }
}

void OLED_show(void)
{
    OLED_Printf(0, 0, " K0:%d K1:%d K2:%d K3:%d",Param.Key0num, Param.Key1num, Param.Key2num, Param.Key3num);
    OLED_Printf(1, 0, " step:%d R:%d C:%d G:%d",step, gServoRunning, gServoCompleted, gServoGroupId);
    /* 串口屏调试: 第3,4行显示 RX次数 结果码 帧长 前几字节 */
    OLED_Printf(2, 0, " S:%d R:%d L:%d pan:%d", gScrDbgRxCnt, gScrDbgResult, gScrDbgSize, Flag.pan);
    OLED_Printf(3, 0, " %02X %02X %02X %02X",gScrDbgRaw[0], gScrDbgRaw[1], gScrDbgRaw[2], gScrDbgRaw[3]);

}


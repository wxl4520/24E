/**
 * ============================================================
 *  Tic-Tac-Toe AI 算法模块  —  井字棋最优决策引擎
 * ============================================================
 *  基于 Minimax + Alpha-Beta 剪枝，在 Cortex-M0+ 上高效运行。
 *
 *  棋盘值定义（来自 K230 识别，详见 UART.c）：
 *    0x00 = 空位
 *    0x01 = 人方棋子（白棋）
 *    0x03 = 机械臂棋子（黑棋）
 *
 *  使用示例（任务4 — AI执黑先行）：
 *    uint8_t pos = AI_FindBestMove(g_ChessBoard, AI_COLOR_BLACK);
 *    if (pos >= 1 && pos <= 9) {
 *        uint16_t mask = 0;
 *        uint8_t piece = AI_GetAvailablePiece(&mask, AI_COLOR_BLACK);
 *        place_piece_to_square(piece, pos);
 *    }
 * ============================================================
 */

#ifndef __TIC_TAC_TOE_AI_H
#define __TIC_TAC_TOE_AI_H

#include <stdint.h>

/* ==================== 常量定义 ==================== */

/* 棋盘格状态（与 K230 识别协议一致） */
#define CELL_EMPTY       0x00    /* 空格 */
#define CELL_HUMAN       0x01    /* 人方棋子（白棋） */
#define CELL_AI_BLACK    0x03    /* 机械臂棋子（黑棋） */
/* 注意: 当 AI 执白时，CELL_HUMAN=0x01 是黑棋，CELL_AI_BLACK 需映射 */
/* 算法内部自动处理，调用只需传 ai_is_black 参数 */

/* AI 执子颜色（先手=黑=1，后手=白=0） */
#define AI_COLOR_BLACK   1
#define AI_COLOR_WHITE   0

/* 棋盘位置 1~9 的位掩码（用于已用棋子追踪） */
/* 黑棋 1~5 使用 bit 0~4，白棋 6~10 使用 bit 5~9 */ 
#define PIECE_MASK_BLACK  0x001F   /* bits 0-4: 黑棋1~5 */
#define PIECE_MASK_WHITE  0x03E0   /* bits 5-9: 白棋6~10 */

/* 游戏结果 */
#define GAME_ONGOING      0        /* 棋局继续 */
#define GAME_AI_WIN       1        /* AI 获胜 */
#define GAME_HUMAN_WIN    2        /* 人方获胜 */
#define GAME_DRAW         3        /* 平局 */

/* ==================== API 函数声明 ==================== */

/**
 * @brief  寻找 AI 最佳落子位置（核心算法）
 * @param  board        : 9 元素棋盘数组，索引 0~8 对应棋盘 1~9 号位
 *                        值: 0x00=空, 0x01=人, 0x03=机械臂
 * @param  ai_is_black  : AI_COLOR_BLACK=执黑先手, AI_COLOR_WHITE=执白后手
 * @return 最佳落子位置 (1~9)，棋盘已满返回 0
 * @note   先手时采用必胜策略（中心→角→边），后手时采用保平争胜策略
 *         若对手出现失误，AI 必能把握机会取胜
 */
uint8_t AI_FindBestMove(const uint8_t board[9], uint8_t ai_is_black);

/**
 * @brief  获取 AI 下一个可用的棋子编号
 * @param  used_mask    : 已使用棋子的位掩码指针（bit0~4=黑棋1~5, bit5~9=白棋6~10）
 *                        函数会自动更新掩码（将对应位置1）
 * @param  ai_is_black  : AI_COLOR_BLACK=取黑棋(1~5), AI_COLOR_WHITE=取白棋(6~10)
 * @return 可用棋子编号 (1~10)，无可用棋子返回 0
 */
uint8_t AI_GetAvailablePiece(uint16_t *used_mask, uint8_t ai_is_black);

/**
 * @brief  判断棋局是否结束及结果
 * @param  board : 9 元素棋盘数组
 * @return GAME_ONGOING(0) / GAME_AI_WIN(1) / GAME_HUMAN_WIN(2) / GAME_DRAW(3)
 */
uint8_t AI_CheckGameOver(const uint8_t board[9]);

/**
 * @brief  棋盘评分（供调试/显示用）
 * @param  board       : 9 元素棋盘数组
 * @param  ai_is_black : AI 颜色
 * @return 当前局面评分（正=AI有利，负=人有利，0=均势）
 * @note   可用于 OLED 显示当前局势优劣
 */
int8_t AI_EvaluateBoard(const uint8_t board[9], uint8_t ai_is_black);

/**
 * @brief  打印棋盘状态到 OLED（第5~7行）
 * @param  board : 9 元素棋盘数组
 */
void AI_PrintBoard(const uint8_t board[9]);

#endif /* __TIC_TAC_TOE_AI_H */

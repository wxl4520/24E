#ifndef __UART_H
#define __UART_H

#include "ti_msp_dl_config.h"
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include "stdint.h"

#define USART_RECEIVE_LENGTH 200    // 接收缓冲区长度

/* ==================== UART0 (k230, 115200) ==================== */
extern uint8_t  UART_Buff[USART_RECEIVE_LENGTH];    // 接收缓冲区（兼容旧名）
extern uint16_t UART_Buff_Length;                   // 接收数据长度（兼容旧名）
extern uint8_t  gEchoData;
extern uint16_t data1;
extern volatile float actual_x;

/* K230 棋盘数据 */
#define K230_BOARD_COUNT  9
extern volatile uint8_t gK230_BoardData[K230_BOARD_COUNT];  // 棋盘1~9数据: 0=无, 0x01=人放, 0x03=机械臂放
extern volatile uint8_t gK230_NewFrame;                      // 棋盘状态帧标志（非0=收到，主循环读后清零）

/* K230 棋子挪动数据 */
extern volatile uint8_t gK230_MoveFrom;              // 装置原放棋子位置（棋盘号 1~9）
extern volatile uint8_t gK230_MoveTo;                // 人挪动到的位置（棋盘号 1~9）
extern volatile uint8_t gK230_NewMoveFrame;          // 挪动帧标志（非0=收到，主循环读后清零）

/* K230 调试变量 */
extern volatile uint8_t gK230_DbgRxCnt;              // 回调调用次数
extern volatile uint8_t gK230_DbgResult;             // 0=未收到 1=成功 2=无帧头 3=帧尾错

/* ==================== UART2 (screen, 9600) ==================== */
extern uint8_t  UART2_RxBuff[USART_RECEIVE_LENGTH];
extern uint16_t UART2_RxLen;

/* 串口屏调试变量 */
extern volatile uint8_t  gScrDbgRxCnt;
extern volatile uint8_t  gScrDbgResult;
extern volatile uint16_t gScrDbgSize;
extern volatile uint8_t  gScrDbgRaw[8];

/* ==================== UART3 (control, 9600) ==================== */
extern uint8_t  UART3_RxBuff[USART_RECEIVE_LENGTH];
extern uint16_t UART3_RxLen;

/* ==================== API ==================== */
void UART_Printf(UART_Regs *uart, char *format, ...);
void UART_All_Init(void);

/* 回调函数 — 用户在各串口空闲中断触发后实现帧处理 */
void HAL_UART0_RxCallback(uint16_t Size);
void HAL_UART2_RxCallback(uint16_t Size);
void HAL_UART3_RxCallback(uint16_t Size);

/* 兼容旧版回调名（指向 UART0） */
#define HAL_UARTEx_RxEventCallback  HAL_UART0_RxCallback

#endif

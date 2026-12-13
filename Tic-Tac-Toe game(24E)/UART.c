#include "UART.h"
#include "ServoBus.h"
#include "mytask.h"
#include <stdlib.h>

/* ==================== UART0 变量 ==================== */
uint8_t  UART_Buff[USART_RECEIVE_LENGTH];     // 接收缓冲区
uint16_t UART_Buff_Length;                    // 当前已接收字节数
uint16_t data1;
uint8_t  gEchoData;
volatile float actual_x;

/* ==================== K230 三帧协议 (UART0) ====================
 *
 * 帧类型1 — 棋盘状态帧: AA [棋盘1]...[棋盘9] AF (11字节)
 *   0x00=无棋子, 0x01=人放, 0x03=机械臂放
 *
 * 帧类型2 — 棋子挪动帧: BB [原位置] [新位置] C4 (4字节)
 *   例: BB 03 06 C4 → 装置原放3号棋盘, 人挪到6号棋盘
 *
 * 帧类型3 — 棋盘旋转帧: EE 45 FF (3字节)
 *   K230 上电检测到棋盘旋转45°后发送, MCU 收到后置 Flag.pan = 1
 */
#define K230_FRAME_HEADER      0xAA           // 棋盘状态帧头
#define K230_FRAME_TAIL        0xAF           // 棋盘状态帧尾
#define K230_FRAME_LEN         11             // 帧头(1) + 棋盘数据(9) + 帧尾(1)
#define K230_BOARD_COUNT       9              // 棋盘数量

#define K230_MOVE_HEADER       0xBB           // 棋子挪动帧头
#define K230_MOVE_TAIL         0xC4           // 棋子挪动帧尾
#define K230_MOVE_FRAME_LEN    4              // 帧头(1) + 原位置(1) + 新位置(1) + 帧尾(1)

#define K230_ROTATE_HEADER     0xEE           // 棋盘旋转帧头
#define K230_ROTATE_TAIL       0xFF           // 棋盘旋转帧尾
#define K230_ROTATE_FRAME_LEN  3              // 帧头(1) + 旋转标志(1) + 帧尾(1)

#define K230_ACCUM_MAX         64             // 累积缓冲区最大长度

/* 棋盘状态帧数据 */
volatile uint8_t gK230_BoardData[K230_BOARD_COUNT];  // 棋盘1~9数据
volatile uint8_t gK230_NewFrame;                      // 棋盘状态帧标志

/* 棋子挪动帧数据 */
volatile uint8_t gK230_MoveFrom;               // 装置原放棋子位置（棋盘号 1~9）
volatile uint8_t gK230_MoveTo;                 // 人挪动到的位置（棋盘号 1~9）
volatile uint8_t gK230_NewMoveFrame;           // 挪动帧标志

/* K230 调试变量 */
volatile uint8_t  gK230_DbgRxCnt;             // 回调被调用次数
volatile uint8_t  gK230_DbgResult;            // 解析结果: 0=未收到 1=成功 2=无有效帧头 3=帧尾错
/* K230 累积缓冲区（两种帧共用） */
static uint8_t  sK230_AccumBuf[K230_ACCUM_MAX];
static uint16_t sK230_AccumLen;

/* ==================== UART2 变量 ==================== */
uint8_t  UART2_RxBuff[USART_RECEIVE_LENGTH];
uint16_t UART2_RxLen;

/* 串口屏调试变量 */
volatile uint8_t  gScrDbgRxCnt;        /* 回调被调用次数 */
volatile uint8_t  gScrDbgResult;       /* 解析结果: 0=未收到 1=成功 2=无帧头 3=无效cmd 4=帧尾错 5=棋子号无效 6=棋盘号无效 */
volatile uint16_t gScrDbgSize;         /* 最后一帧长度 */
volatile uint8_t  gScrDbgRaw[8];       /* 前8字节原始数据 */

/* ==================== UART3 变量 ==================== */
uint8_t  UART3_RxBuff[USART_RECEIVE_LENGTH];
uint16_t UART3_RxLen;

/* ====================================================================
 * 通用辅助函数
 * ==================================================================== */

/**
 * @brief  从 RX FIFO 取出所有数据，存入缓冲区
 * @param  uart  串口实例
 * @param  buf   目标缓冲区
 * @param  len   当前长度指针（会被更新）
 */
static void UART_ReadFIFO(UART_Regs *uart, uint8_t *buf, uint16_t *len)
{
    while (DL_UART_Main_isRXFIFOEmpty(uart) == false)
    {
        if (*len < USART_RECEIVE_LENGTH - 1)
        {
            buf[(*len)++] = DL_UART_Main_receiveData(uart);
            buf[*len] = '\0';
        }
        else
        {
            // 缓冲区满，丢弃溢出字节，防止死循环
            DL_UART_Main_receiveData(uart);
        }
    }
}

/**
 * @brief  为指定串口配置 FIFO + RX 超时（硬件空闲检测）
 * @param  uart  串口实例
 * @note   SysConfig 已初始化了波特率/引脚/使能RX中断，
 *         此处仅追加 FIFO 和超时中断的配置
 */
static void UART_ConfigFIFO_Idle(UART_Regs *uart)
{
    DL_UART_Main_enableFIFOs(uart);
    /* RX FIFO 半满时触发 RX 中断，保证大数据帧不溢出 */
    DL_UART_Main_setRXFIFOThreshold(uart, DL_UART_MAIN_RX_FIFO_LEVEL_1_2_FULL);
    /* RX 超时 ≈ 32 bit times（~3.5 字符时间），空闲后触发帧结束 */
    DL_UART_Main_setRXInterruptTimeout(uart, 1);
    /* 使能 RX 超时中断（RX 中断已在 SysConfig 中使能） */
    DL_UART_Main_enableInterrupt(uart, DL_UART_MAIN_INTERRUPT_RX_TIMEOUT_ERROR);
}

/* ====================================================================
 * 串口格式化打印（与硬件无关，保持不变）
 * ==================================================================== */
void UART_Printf(UART_Regs *uart, char *format, ...)
{
    char String[128] = {0};
    va_list arg;

    va_start(arg, format);
    vsprintf(String, format, arg);
    va_end(arg);

    uint8_t Length = strlen(String);
    for (uint8_t i = 0; i < Length; i++)
    {
        DL_UART_Main_transmitData(uart, String[i]);
        while (DL_UART_Main_isBusy(uart) == true);
    }
}

/* ====================================================================
 * UART0 中断服务函数 (k230, 115200)
 * ==================================================================== */
void UART0_IRQHandler(void)
{
    switch (DL_UART_Main_getPendingInterrupt(UART0))
    {
        case DL_UART_MAIN_IIDX_RX:
            // FIFO 达到阈值，取出数据防止溢出
            UART_ReadFIFO(UART0, UART_Buff, &UART_Buff_Length);
            break;

        case DL_UART_MAIN_IIDX_RX_TIMEOUT_ERROR:
            // 硬件检测到线路空闲 → 一帧数据接收完成
            UART_ReadFIFO(UART0, UART_Buff, &UART_Buff_Length);
            HAL_UART0_RxCallback(UART_Buff_Length);
            UART_Buff_Length = 0;
            break;

        default:
            break;
    }
}

/* ====================================================================
 * UART2 中断服务函数 (screen, 9600)
 * ==================================================================== */
void UART2_IRQHandler(void)
{
    switch (DL_UART_Main_getPendingInterrupt(UART2))
    {
        case DL_UART_MAIN_IIDX_RX:
            UART_ReadFIFO(UART2, UART2_RxBuff, &UART2_RxLen);
            break;

        case DL_UART_MAIN_IIDX_RX_TIMEOUT_ERROR:
            UART_ReadFIFO(UART2, UART2_RxBuff, &UART2_RxLen);
            HAL_UART2_RxCallback(UART2_RxLen);
            UART2_RxLen = 0;
            break;

        default:
            break;
    }
}

/* ====================================================================
 * UART3 中断服务函数 (control, 9600)
 * ==================================================================== */
void UART3_IRQHandler(void)
{
    switch (DL_UART_Main_getPendingInterrupt(UART3))
    {
        case DL_UART_MAIN_IIDX_RX:
            UART_ReadFIFO(UART3, UART3_RxBuff, &UART3_RxLen);
            break;

        case DL_UART_MAIN_IIDX_RX_TIMEOUT_ERROR:
            UART_ReadFIFO(UART3, UART3_RxBuff, &UART3_RxLen);
            HAL_UART3_RxCallback(UART3_RxLen);
            UART3_RxLen = 0;
            break;

        default:
            break;
    }
}

/* ====================================================================
 * 初始化 — 配置 FIFO+硬件空闲检测，并使能所有 NVIC
 * ==================================================================== */
void UART_All_Init(void)
{
    // 为三个串口追加 FIFO + 超时中断配置
    UART_ConfigFIFO_Idle(UART0);
    UART_ConfigFIFO_Idle(UART2);
    UART_ConfigFIFO_Idle(UART3);

    // 使能各串口的 NVIC 中断
    NVIC_ClearPendingIRQ(UART0_INT_IRQn);
    NVIC_EnableIRQ(UART0_INT_IRQn);

    NVIC_ClearPendingIRQ(UART2_INT_IRQn);
    NVIC_EnableIRQ(UART2_INT_IRQn);

    NVIC_ClearPendingIRQ(UART3_INT_IRQn);
    NVIC_EnableIRQ(UART3_INT_IRQn);
}

/* ====================================================================
 * K230 双帧协议解析（UART0, 115200）
 *
 * 帧类型1: AA [棋盘1] ... [棋盘9] AF — 11字节棋盘状态
 * 帧类型2: BB [原位置] [新位置] C4   — 4字节棋子挪动
 * 帧类型3: EE 45 FF                  — 3字节棋盘旋转45°
 *
 * 三种帧共用累积缓冲区，按帧头字节分发处理
 * ==================================================================== */

/**
 * @brief  从累积缓冲区提取 K230 帧（支持 AA 棋盘状态帧、BB 棋子挪动帧、EE 旋转帧）
 * @note   while 循环以最短帧长(3)为门限，按帧头字节(AA/BB/EE)分发处理分支
 */
static void K230_ProcessAccumulated(void)
{
    gK230_DbgResult = 0;

    while (sK230_AccumLen >= K230_ROTATE_FRAME_LEN)   /* 三种帧的最小长度 */
    {
        uint16_t pos;
        uint8_t  header;

        /* 扫描帧头 0xAA / 0xBB / 0xEE */
        for (pos = 0; pos < sK230_AccumLen; pos++)
        {
            header = sK230_AccumBuf[pos];
            if (header == K230_FRAME_HEADER || header == K230_MOVE_HEADER || header == K230_ROTATE_HEADER) break;
        }

        /* 没找到任何有效帧头 → 清空累积区 */
        if (pos >= sK230_AccumLen)
        {
            gK230_DbgResult = 2;
            sK230_AccumLen = 0;
            return;
        }

        /* 丢弃帧头前的垃圾字节 */
        if (pos > 0)
        {
            memmove(sK230_AccumBuf, sK230_AccumBuf + pos, sK230_AccumLen - pos);
            sK230_AccumLen -= pos;
        }

        header = sK230_AccumBuf[0];

        /* ================================================================
         * 分支1: 棋盘状态帧 (AA ... AF, 11字节)
         * ================================================================ */
        if (header == K230_FRAME_HEADER)
        {
            if (sK230_AccumLen < K230_FRAME_LEN) return;   /* 数据不够，等下次回调 */

            if (sK230_AccumBuf[K230_FRAME_LEN - 1] != K230_FRAME_TAIL)
            {
                /* 帧尾不匹配 → 丢弃帧头字节 */
                gK230_DbgResult = 3;
                sK230_AccumLen--;
                memmove(sK230_AccumBuf, sK230_AccumBuf + 1, sK230_AccumLen);
                continue;
            }

            /* 提取9个棋盘数据 */
            memcpy((void *)gK230_BoardData, &sK230_AccumBuf[1], K230_BOARD_COUNT);
            gK230_NewFrame = 1;
            gK230_DbgResult = 1;

            sK230_AccumLen -= K230_FRAME_LEN;
            if (sK230_AccumLen > 0)
            {
                memmove(sK230_AccumBuf, sK230_AccumBuf + K230_FRAME_LEN, sK230_AccumLen);
            }
        }
        /* ================================================================
         * 分支2: 棋子挪动帧 (BB [原位置] [新位置] C4, 4字节)
         * ================================================================ */
        else if (header == K230_MOVE_HEADER)
        {
            if (sK230_AccumLen < K230_MOVE_FRAME_LEN) return;

            if (sK230_AccumBuf[K230_MOVE_FRAME_LEN - 1] != K230_MOVE_TAIL)
            {
                gK230_DbgResult = 3;
                sK230_AccumLen--;
                memmove(sK230_AccumBuf, sK230_AccumBuf + 1, sK230_AccumLen);
                continue;
            }

            /* 提取原位置和新位置 */
            gK230_MoveFrom = sK230_AccumBuf[1];
            gK230_MoveTo   = sK230_AccumBuf[2];
            gK230_NewMoveFrame = 1;
            gK230_DbgResult = 1;

            sK230_AccumLen -= K230_MOVE_FRAME_LEN;
            if (sK230_AccumLen > 0)
            {
                memmove(sK230_AccumBuf, sK230_AccumBuf + K230_MOVE_FRAME_LEN, sK230_AccumLen);
            }
        }
        /* ================================================================
         * 分支3: 棋盘旋转帧 (EE 45 FF, 3字节)
         * ================================================================ */
        else /* header == K230_ROTATE_HEADER */
        {
            if (sK230_AccumLen < K230_ROTATE_FRAME_LEN) return;

            if (sK230_AccumBuf[K230_ROTATE_FRAME_LEN - 1] != K230_ROTATE_TAIL)
            {
                gK230_DbgResult = 3;
                sK230_AccumLen--;
                memmove(sK230_AccumBuf, sK230_AccumBuf + 1, sK230_AccumLen);
                continue;
            }

            /* 棋盘旋转45° */
            Flag.pan = 1;
            gK230_DbgResult = 1;

            sK230_AccumLen -= K230_ROTATE_FRAME_LEN;
            if (sK230_AccumLen > 0)
            {
                memmove(sK230_AccumBuf, sK230_AccumBuf + K230_ROTATE_FRAME_LEN, sK230_AccumLen);
            }
        }
    }
}

/**
 * @brief  UART0 空闲回调（K230 棋盘数据帧接收完成）
 * @param  Size  本段数据长度
 * @note   将接收字节追加到累积缓冲区，然后尝试提取完整 K230 帧
 */
void HAL_UART0_RxCallback(uint16_t Size)
{
    uint16_t copyLen;

    gK230_DbgRxCnt++;

    /* 追加到累积缓冲区 */
    copyLen = Size;
    if (sK230_AccumLen + copyLen > K230_ACCUM_MAX)
    {
        /* 溢出保护：丢弃最早的数据 */
        uint16_t overflow = (sK230_AccumLen + copyLen) - K230_ACCUM_MAX;
        if (overflow < sK230_AccumLen)
        {
            memmove(sK230_AccumBuf, sK230_AccumBuf + overflow, sK230_AccumLen - overflow);
            sK230_AccumLen -= overflow;
        }
        else
        {
            sK230_AccumLen = 0;
        }
        if (copyLen > K230_ACCUM_MAX) copyLen = K230_ACCUM_MAX;
    }
    memcpy(sK230_AccumBuf + sK230_AccumLen, UART_Buff, copyLen);
    sK230_AccumLen += copyLen;

    /* 尝试提取完整帧 */
    K230_ProcessAccumulated();
}

/* ====================================================================
 * 串口屏协议解析（UART2, 9600）
 *
 * 帧格式: CC [cmd] [params...] DD
 *   任务1: CC 01 XX DD        (XX=0x0B~0x0F → 黑棋号)
 *   任务2: CC 02 XX YY DD     (XX=0x0B~0x0F/0x15~0x19 → 棋子号; YY=0x01~0x09 → 棋盘号)
 *   任务3: CC 03 XX YY DD     (XX=0x0B~0x0F/0x15~0x19 → 棋子号; YY=0x01~0x09 → 棋盘号, 棋盘旋转45°)
 *   任务4: CC 04 XX YY DD     (XX=0x0B~0x0F → 黑棋号; YY=0x01~0x09 → 棋盘号)
 *   任务5: CC 05 DD
 *
 * 解析后将参数写入 Param.Key*num，由主循环按键逻辑统一分发任务
 * ==================================================================== */

#define SCREEN_FRAME_HEADER  0xCC
#define SCREEN_FRAME_TAIL    0xDD

#define SCREEN_CMD_TASK1     0x01
#define SCREEN_CMD_TASK2     0x02
#define SCREEN_CMD_TASK3     0x03
#define SCREEN_CMD_TASK4     0x04
#define SCREEN_CMD_TASK5     0x05

#define SCREEN_HEADER_EE     0xEE   /* 反馈帧帧头 */
#define SCREEN_TAIL_EE       0xFF   /* 反馈帧帧尾 */
#define SCREEN_EE_TASK4      0x44   /* 任务4反馈 */
#define SCREEN_EE_TASK5      0x55   /* 任务5反馈 */

#define SCREEN_ACCUM_MAX     64     /* 累积缓冲区最大长度 */

/* 累积缓冲区: 跨回调拼接字节，解决逐字节到达问题 */
static uint8_t  sScrAccumBuf[SCREEN_ACCUM_MAX];
static uint16_t sScrAccumLen;

/**
 * @brief  HEX 棋子号 → Key2num 映射
 * @param  hex  HEX 值 (0x0B~0x0F 黑棋, 0x15~0x19 白棋)
 * @return Key2num 值 (1~10), 无效值返回 0
 */
static uint8_t Screen_MapPiece(uint8_t hex)
{
    if (hex >= 0x0B && hex <= 0x0F) return hex - 0x0A;   /* 0x0B→1 … 0x0F→5 (黑棋) */
    if (hex >= 0x15 && hex <= 0x19) return hex - 0x0F;   /* 0x15→6 … 0x19→10 (白棋) */
    return 0;
}

/**
 * @brief  HEX 棋盘号 → Key3num 映射
 * @param  hex  HEX 值 (0x01~0x09)
 * @return Key3num 值 (1~9), 无效值返回 0
 */
static uint8_t Screen_MapSquare(uint8_t hex)
{
    if (hex >= 0x01 && hex <= 0x09) return hex;
    return 0;
}

/**
 * @brief  获取指定命令对应的帧总长度（含帧头帧尾）
 * @param  cmd  命令字节
 * @return 帧长度，0 表示未知命令
 */
static uint8_t Screen_GetFrameLen(uint8_t cmd)
{
    switch (cmd)
    {
        case SCREEN_CMD_TASK1: return 4;   /* CC 01 XX DD */
        case SCREEN_CMD_TASK2: return 5;   /* CC 02 XX YY DD */
        case SCREEN_CMD_TASK3: return 5;   /* CC 03 XX YY DD */
        case SCREEN_CMD_TASK4: return 5;   /* CC 04 XX YY DD */
        case SCREEN_CMD_TASK5: return 3;   /* CC 05 DD */
        default:               return 0;
    }
}

/**
 * @brief  解析一帧完整数据并写入 Param（帧头帧尾已校验）
 * @param  data  指向帧起始（含帧头 CC）
 * @param  cmd   命令字节
 * @return 1=成功, 0=参数无效
 */
static uint8_t Screen_ApplyFrame(const uint8_t *data, uint8_t cmd)
{
    uint8_t key2, key3;

    switch (cmd)
    {
        case SCREEN_CMD_TASK1:   /* CC 01 XX DD */
            key2 = Screen_MapPiece(data[2]);
            if (key2 == 0) { gScrDbgResult = 5; return 0; }
            Param.Key0num = 1;
            Param.Key1num = 1;
            Param.Key2num = key2;
            gScrDbgResult = 1;
            return 1;

        case SCREEN_CMD_TASK2:   /* CC 02 XX YY DD */
            key2 = Screen_MapPiece(data[2]);
            key3 = Screen_MapSquare(data[3]);
            if (key2 == 0) { gScrDbgResult = 5; return 0; }
            if (key3 == 0) { gScrDbgResult = 6; return 0; }
            Param.Key0num = 2;
            Param.Key1num = 1;
            Param.Key2num = key2;
            Param.Key3num = key3;
            gScrDbgResult = 1;
            return 1;

        case SCREEN_CMD_TASK3:   /* CC 03 XX YY DD */
            key2 = Screen_MapPiece(data[2]);
            key3 = Screen_MapSquare(data[3]);
            if (key2 == 0) { gScrDbgResult = 5; return 0; }
            if (key3 == 0) { gScrDbgResult = 6; return 0; }
            Param.Key0num = 3;
            Param.Key1num = 1;
            Param.Key2num = key2;
            Param.Key3num = key3;
            gScrDbgResult = 1;
            return 1;

        case SCREEN_CMD_TASK4:   /* CC 04 XX YY DD */
            key2 = Screen_MapPiece(data[2]);
            key3 = Screen_MapSquare(data[3]);
            if (key2 == 0) { gScrDbgResult = 5; return 0; }
            if (key3 == 0) { gScrDbgResult = 6; return 0; }
            Param.Key0num = 4;
            Param.Key1num = 1;
            Param.Key2num = key2;
            Param.Key3num = key3;
            gScrDbgResult = 1;
            return 1;

        case SCREEN_CMD_TASK5:   /* CC 05 DD */
            Param.Key0num = 5;
            Param.Key1num = 1;
            gScrDbgResult = 1;
            return 1;

        default:
            gScrDbgResult = 3;
            return 0;
    }
}

/**
 * @brief  从累积缓冲区中尝试提取一个完整帧
 * @note   跨回调累积字节，按 CC/DD 或 EE/FF 边界识别帧
 */
static void Screen_ProcessAccumulated(void)
{
    uint16_t pos;
    uint8_t  header;      /* 帧头类型: SCREEN_FRAME_HEADER(CC) 或 SCREEN_HEADER_EE(EE) */
    uint8_t  tail;         /* 期望帧尾 */
    uint8_t  frameLen;

    gScrDbgResult = 0;

    /* 扫描帧头: 找第一个 CC 或 EE */
    header = 0;
    for (pos = 0; pos < sScrAccumLen; pos++)
    {
        if (sScrAccumBuf[pos] == SCREEN_FRAME_HEADER ||
            sScrAccumBuf[pos] == SCREEN_HEADER_EE)
        {
            header = sScrAccumBuf[pos];
            break;
        }
    }

    /* 丢弃帧头前的垃圾字节 */
    if (pos > 0)
    {
        memmove(sScrAccumBuf, sScrAccumBuf + pos, sScrAccumLen - pos);
        sScrAccumLen -= pos;
        pos = 0;
    }

    /* 没找到任何帧头 → 清空累积区 */
    if (header == 0)
    {
        gScrDbgResult = 2;
        sScrAccumLen = 0;
        return;
    }

    /* ==== EE 反馈帧处理 (EE XX FF, 固定 3 字节) ==== */
    if (header == SCREEN_HEADER_EE)
    {
        tail = SCREEN_TAIL_EE;
        frameLen = 3;   /* EE XX FF 固定 3 字节 */

        /* 数据还不够 → 继续等待 */
        if (sScrAccumLen < frameLen) return;

        /* 校验帧尾 */
        if (sScrAccumBuf[frameLen - 1] != tail)
        {
            gScrDbgResult = 4;
            sScrAccumLen--;
            memmove(sScrAccumBuf, sScrAccumBuf + 1, sScrAccumLen);
            return;
        }

        /* 根据 XX 发送数据到 UART0(k230) */
        uint8_t eeData = sScrAccumBuf[1];
        if (eeData == SCREEN_EE_TASK4)
        {
            DL_UART_Main_transmitData(UART0, 0x04);
            while (DL_UART_Main_isBusy(UART0) == true);
            gScrDbgResult = 1;
        }
        else if (eeData == SCREEN_EE_TASK5)
        {
            Param.Key0num = 5;
            Param.Key1num = 1;
            DL_UART_Main_transmitData(UART0, 0x05);
            while (DL_UART_Main_isBusy(UART0) == true);
            gScrDbgResult = 1;
        }
        else
        {
            gScrDbgResult = 3;   /* 无效 EE 子类型 */
        }

        /* 从累积区移除已处理的帧 */
        sScrAccumLen -= frameLen;
        if (sScrAccumLen > 0)
        {
            memmove(sScrAccumBuf, sScrAccumBuf + frameLen, sScrAccumLen);
        }
        return;
    }

    /* ==== CC 命令帧处理 (CC XX ... DD) ==== */
    /* 帧头后没有命令字节 → 继续等待 */
    if (sScrAccumLen < 2) return;

    uint8_t cmd = sScrAccumBuf[1];
    frameLen = Screen_GetFrameLen(cmd);

    if (frameLen == 0)
    {
        /* 无效命令 → 丢弃帧头字节，继续扫描 */
        gScrDbgResult = 3;
        sScrAccumLen--;
        memmove(sScrAccumBuf, sScrAccumBuf + 1, sScrAccumLen);
        return;
    }

    /* 数据还不够一帧 → 继续等待 */
    if (sScrAccumLen < frameLen) return;

    /* 校验帧尾 */
    if (sScrAccumBuf[frameLen - 1] != SCREEN_FRAME_TAIL)
    {
        /* 帧尾不匹配 → 丢弃帧头字节，继续扫描 */
        gScrDbgResult = 4;
        sScrAccumLen--;
        memmove(sScrAccumBuf, sScrAccumBuf + 1, sScrAccumLen);
        return;
    }

    /* 完整帧 → 解析 */
    Screen_ApplyFrame(sScrAccumBuf, cmd);

    /* 从累积区移除已处理的帧 */
    sScrAccumLen -= frameLen;
    if (sScrAccumLen > 0)
    {
        memmove(sScrAccumBuf, sScrAccumBuf + frameLen, sScrAccumLen);
    }
}

/**
 * @brief  UART2 空闲回调（screen, 一帧接收完成）
 * @param  Size  本帧数据长度
 * @note   将接收字节追加到累积缓冲区，然后尝试提取完整帧
 */
void HAL_UART2_RxCallback(uint16_t Size)
{
    uint16_t i, copyLen;

    gScrDbgRxCnt++;
    gScrDbgSize = Size;
    for (i = 0; i < 8 && i < Size; i++)
    {
        gScrDbgRaw[i] = UART2_RxBuff[i];
    }

    /* 追加到累积缓冲区 */
    copyLen = Size;
    if (sScrAccumLen + copyLen > SCREEN_ACCUM_MAX)
    {
        /* 溢出保护：丢弃最早的数据 */
        uint16_t overflow = (sScrAccumLen + copyLen) - SCREEN_ACCUM_MAX;
        if (overflow < sScrAccumLen)
        {
            memmove(sScrAccumBuf, sScrAccumBuf + overflow, sScrAccumLen - overflow);
            sScrAccumLen -= overflow;
        }
        else
        {
            sScrAccumLen = 0;
        }
        if (copyLen > SCREEN_ACCUM_MAX) copyLen = SCREEN_ACCUM_MAX;
    }
    memcpy(sScrAccumBuf + sScrAccumLen, UART2_RxBuff, copyLen);
    sScrAccumLen += copyLen;

    /* 尝试提取完整帧 */
    Screen_ProcessAccumulated();
}

/**
 * @brief  UART3 空闲回调（control, 一帧接收完成）
 * @note   将接收数据喂入 ServoBus 协议解析器
 */
void HAL_UART3_RxCallback(uint16_t Size)
{
    ServoBus_FeedData(UART3_RxBuff, Size);
}

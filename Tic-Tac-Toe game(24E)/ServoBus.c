/**
 * @file    ServoBus.c
 * @brief   LSC 系列舵机控制板通信协议 — 实现
 */

#include "ServoBus.h"
#include "ti_msp_dl_config.h"   /* UART3 (control), DL_UART_Main_xxx */

/* ================================================================
 *  内部常量
 * ================================================================ */
#define FRAME_BUF_SIZE   (SERVOBUS_MAX_PARAMS + 2)  /* Length + Cmd + Params */

/* ================================================================
 *  状态机
 * ================================================================ */
typedef enum {
    STATE_HEADER1,      /**< 等待第一个 0x55 */
    STATE_HEADER2,      /**< 等待第二个 0x55 */
    STATE_LENGTH,       /**< 接收 Length 字节 */
    STATE_DATA,         /**< 接收 Cmd + Params */
} ServoBus_State_t;

/* ================================================================
 *  静态变量
 * ================================================================ */
static ServoBus_State_t  gState     = STATE_HEADER1;  /**< 当前解析状态 */
static uint8_t           gFrameBuf[FRAME_BUF_SIZE];   /**< 帧数据缓冲 */
static uint8_t           gFrameIdx  = 0;              /**< 当前已收数据偏移 */
static uint8_t           gFrameLen  = 0;              /**< 本帧预期 Length */

/* 回调指针 */
static ServoBus_ActionRunCallback      gOnActionRun      = NULL;
static ServoBus_ActionStopCallback     gOnActionStop     = NULL;
static ServoBus_ActionCompleteCallback gOnActionComplete = NULL;

/* ================================================================
 *  前向声明
 * ================================================================ */
static void ServoBus_SendRaw(const uint8_t *data, uint8_t len);
static void ServoBus_OnFrame(const uint8_t *frame, uint8_t len);

/* ================================================================
 *  底层发送
 * ================================================================ */

/**
 * @brief 通过 UART3 逐字节发送数据
 * @param data  数据指针
 * @param len   数据长度
 * @note  使用忙等发送，不可在 ISR 中调用
 */
static void ServoBus_SendRaw(const uint8_t *data, uint8_t len)
{
    for (uint8_t i = 0; i < len; i++)
    {
        DL_UART_Main_transmitData(UART3, data[i]);
        while (DL_UART_Main_isBusy(UART3) == true);
    }
}

/**
 * @brief 构建完整帧并发送
 * @param cmd    指令码
 * @param params 参数数组
 * @param n      参数个数
 */
static void ServoBus_SendFrame(uint8_t cmd, const uint8_t *params, uint8_t n)
{
    uint8_t buf[SERVOBUS_MAX_PARAMS + 4];   /* 2 帧头 + 1 Length + 1 Cmd + N */
    uint8_t length = n + 2;                  /* Length = 参数数 + Cmd + Length自身 */

    buf[0] = SERVOBUS_HEADER;
    buf[1] = SERVOBUS_HEADER;
    buf[2] = length;
    buf[3] = cmd;

    for (uint8_t i = 0; i < n; i++)
    {
        buf[4 + i] = params[i];
    }

    ServoBus_SendRaw(buf, length + 2);       /* +2 = 两个帧头 */
}

/* ================================================================
 *  指令发送 API
 * ================================================================ */

/**
 * @brief 舵机转动指令
 *
 * 帧结构: 0x55 0x55 Length 0x03 Count TimeL TimeH [ID AngleL AngleH]...
 * Length = servoCount * 3 + 5
 */
void ServoBus_ServoMove(uint8_t servoCount, uint16_t timeMs,
                        const uint8_t *servoIds, const uint16_t *angles)
{
    uint8_t params[SERVOBUS_MAX_PARAMS];
    uint8_t idx = 0;

    /* 参数: 舵机总数 */
    params[idx++] = servoCount;

    /* 参数: 时间（低位在前） */
    params[idx++] = (uint8_t)(timeMs & 0xFF);
    params[idx++] = (uint8_t)((timeMs >> 8) & 0xFF);

    /* 参数: 每个舵机的 ID + 角度（低位在前） */
    for (uint8_t i = 0; i < servoCount; i++)
    {
        params[idx++] = servoIds[i];
        params[idx++] = (uint8_t)(angles[i] & 0xFF);
        params[idx++] = (uint8_t)((angles[i] >> 8) & 0xFF);
    }

    ServoBus_SendFrame(CMD_SERVO_MOVE, params, idx);
}

/**
 * @brief 运行动作组指令
 *
 * 帧结构: 0x55 0x55 0x05 0x06 GroupNum RunCntL RunCntH
 * 次数填 0 代表无限循环
 */
void ServoBus_ActionGroupRun(uint8_t groupNum, uint16_t runCount)
{
    uint8_t params[3];
    params[0] = groupNum;
    params[1] = (uint8_t)(runCount & 0xFF);
    params[2] = (uint8_t)((runCount >> 8) & 0xFF);

    ServoBus_SendFrame(CMD_ACTION_GROUP_RUN, params, 3);
}

/**
 * @brief 停止动作组指令
 *
 * 帧结构: 0x55 0x55 0x02 0x07 （无参数）
 */
void ServoBus_ActionGroupStop(void)
{
    ServoBus_SendFrame(CMD_ACTION_GROUP_STOP, NULL, 0);
}

/* ================================================================
 *  接收解析（逐字节状态机）
 * ================================================================ */

/**
 * @brief 喂入一个字节到解析器
 * @note  在 ISR 上下文中调用，仅做轻量状态切换
 */
void ServoBus_ParseByte(uint8_t byte)
{
    switch (gState)
    {
        case STATE_HEADER1:
            if (byte == SERVOBUS_HEADER)
            {
                gState = STATE_HEADER2;
            }
            /* 不是 0x55 则忽略，继续等待 */
            break;

        case STATE_HEADER2:
            if (byte == SERVOBUS_HEADER)
            {
                gState = STATE_LENGTH;
            }
            else
            {
                /* 第二个字节不是 0x55 → 回到起始状态 */
                gState = STATE_HEADER1;
            }
            break;

        case STATE_LENGTH:
            gFrameLen = byte;
            if (gFrameLen < 2 || gFrameLen > FRAME_BUF_SIZE)
            {
                /* Length 非法，复位 */
                gState = STATE_HEADER1;
            }
            else
            {
                gFrameBuf[0] = byte;   /* 存入 Length */
                gFrameIdx = 0;
                gState = STATE_DATA;
            }
            break;

        case STATE_DATA:
            /* gFrameBuf[0] 存 Length, [1..] 存 Cmd + Params */
            gFrameBuf[1 + gFrameIdx] = byte;
            gFrameIdx++;

            if (gFrameIdx >= gFrameLen - 1)   /* Length含自身，数据=Length-1字节 */
            {
                /* 一帧接收完整 */
                ServoBus_OnFrame(gFrameBuf, gFrameLen);
                gState = STATE_HEADER1;
            }
            break;

        default:
            gState = STATE_HEADER1;
            break;
    }
}

/**
 * @brief 批量喂入数据（推荐在 UART 空闲回调中使用）
 */
void ServoBus_FeedData(const uint8_t *data, uint16_t len)
{
    for (uint16_t i = 0; i < len; i++)
    {
        ServoBus_ParseByte(data[i]);
    }
}

/* ================================================================
 *  帧处理 & 回调分发
 * ================================================================ */

/**
 * @brief 收到完整帧后分发到对应回调
 * @param frame  帧数据（从 Length 字节开始: [Length, Cmd, Prm1, Prm2, ...]）
 * @param len    Length 字段值
 */
static void ServoBus_OnFrame(const uint8_t *frame, uint8_t len)
{
    uint8_t cmd = frame[1];    /* frame[0]=Length, frame[1]=Cmd */

    switch (cmd)
    {
        case CMD_ACTION_GROUP_RUN:          /* 0x06 — 动作组启动上报 */
            if (len >= 5 && gOnActionRun != NULL)
            {
                uint8_t  groupNum = frame[2];
                uint16_t runCount = (uint16_t)frame[3]
                                  | ((uint16_t)frame[4] << 8);
                gOnActionRun(groupNum, runCount);
            }
            break;

        case CMD_ACTION_GROUP_STOP:         /* 0x07 — 动作组强制停止上报 */
            if (gOnActionStop != NULL)
            {
                gOnActionStop();
            }
            break;

        case CMD_ACTION_GROUP_COMPLETE:     /* 0x08 — 动作组执行完成上报 */
            if (len >= 5 && gOnActionComplete != NULL)
            {
                uint8_t  groupNum = frame[2];
                uint16_t runCount = (uint16_t)frame[3]
                                  | ((uint16_t)frame[4] << 8);
                gOnActionComplete(groupNum, runCount);
            }
            break;

        default:
            /* 未知指令，静默忽略 */
            break;
    }
}

/* ================================================================
 *  初始化和回调注册
 * ================================================================ */

void ServoBus_Init(void)
{
    gState         = STATE_HEADER1;
    gFrameIdx      = 0;
    gFrameLen      = 0;
    /* 回调指针保持不变（用户应在 Init 前注册） */
}

void ServoBus_RegisterActionRunCallback(ServoBus_ActionRunCallback cb)
{
    gOnActionRun = cb;
}

void ServoBus_RegisterActionStopCallback(ServoBus_ActionStopCallback cb)
{
    gOnActionStop = cb;
}

void ServoBus_RegisterActionCompleteCallback(ServoBus_ActionCompleteCallback cb)
{
    gOnActionComplete = cb;
}

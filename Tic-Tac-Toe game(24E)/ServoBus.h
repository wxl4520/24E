/**
 * @file    ServoBus.h
 * @brief   LSC 系列舵机控制板通信协议模块
 * @note    协议版本 V1.1 — 帧格式: 0x55 0x55 + Length + Cmd + Params
 *          串口参数: 9600-8-N-1, 无校验和
 *
 * 使用步骤:
 *   1. 在 main.c 中 #include "ServoBus.h"
 *   2. 在 main() 中调用 ServoBus_Init() 注册回调
 *   3. 调用 ServoBus_ServoMove() / ServoBus_ActionGroupRun() 等发送指令
 *   4. 在回调中处理控制板主动上报的状态
 */

#ifndef __SERVOBUS_H
#define __SERVOBUS_H

#include <stdint.h>

/* ================================================================
 *  协议常量
 * ================================================================ */
#define SERVOBUS_HEADER             0x55    /**< 帧头字节 */
#define SERVOBUS_HEADER_LEN         2       /**< 帧头长度 */

/* 指令码 */
#define CMD_SERVO_MOVE              0x03    /**< 舵机转动（上位机→控制板） */
#define CMD_ACTION_GROUP_RUN        0x06    /**< 动作组启动（双向: 下发/上报） */
#define CMD_ACTION_GROUP_STOP       0x07    /**< 动作组停止（双向: 下发/上报） */
#define CMD_ACTION_GROUP_COMPLETE   0x08    /**< 动作组执行完成（控制板→上位机） */

/* 帧长相关 */
#define SERVOBUS_MAX_PARAMS         200     /**< 最大参数长度（不含 Length+Cmd） */

/* ================================================================
 *  回调函数类型
 *  在 ISR 上下文中调用，请尽量只置标志位，不要做耗时操作
 * ================================================================ */

/**
 * @brief 动作组启动/运行时上报回调
 * @param groupNum  动作组编号
 * @param runCount  运行次数（0 代表无限循环）
 */
typedef void (*ServoBus_ActionRunCallback)(uint8_t groupNum, uint16_t runCount);

/**
 * @brief 动作组停止上报回调（无参数）
 */
typedef void (*ServoBus_ActionStopCallback)(void);

/**
 * @brief 动作组执行完成上报回调
 * @param groupNum  动作组编号
 * @param runCount  运行次数
 */
typedef void (*ServoBus_ActionCompleteCallback)(uint8_t groupNum, uint16_t runCount);

/* ================================================================
 *  公共 API
 * ================================================================ */

/**
 * @brief 初始化 ServoBus 模块（注册回调请在此之前完成）
 */
void ServoBus_Init(void);

/**
 * @brief 舵机转动指令 — 控制一个或多个舵机在指定时间内转到目标角度
 * @param servoCount  舵机数量
 * @param timeMs      转动时间（毫秒）
 * @param servoIds    舵机 ID 数组（长度 = servoCount）
 * @param angles      目标角度数组（长度 = servoCount，单位: 舵机点位，对应 0~180° 映射为 500~2500）
 */
void ServoBus_ServoMove(uint8_t servoCount, uint16_t timeMs,
                        const uint8_t *servoIds, const uint16_t *angles);

/**
 * @brief 运行动作组指令
 * @param groupNum  动作组编号
 * @param runCount  运行次数（0 = 无限循环）
 */
void ServoBus_ActionGroupRun(uint8_t groupNum, uint16_t runCount);

/**
 * @brief 停止动作组指令（无参数，没有运行动作组时下发也无影响）
 */
void ServoBus_ActionGroupStop(void);

/**
 * @brief 喂入一个字节到协议解析器（由 UART 回调调用）
 * @param byte  接收到的字节
 * @note  每收到一个完整帧，自动触发对应回调
 */
void ServoBus_ParseByte(uint8_t byte);

/**
 * @brief 批量喂入数据（由 UART 空闲回调调用，效率更高）
 * @param data  数据缓冲区
 * @param len   数据长度
 */
void ServoBus_FeedData(const uint8_t *data, uint16_t len);

/* ================================================================
 *  回调注册
 * ================================================================ */

void ServoBus_RegisterActionRunCallback(ServoBus_ActionRunCallback cb);
void ServoBus_RegisterActionStopCallback(ServoBus_ActionStopCallback cb);
void ServoBus_RegisterActionCompleteCallback(ServoBus_ActionCompleteCallback cb);

#endif /* __SERVOBUS_H */

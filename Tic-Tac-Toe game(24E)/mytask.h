#ifndef __mytask_H
#define __mytask_H

#include "ti_msp_dl_config.h"
#include "oled_software_i2c.h"
#include "main.h"

#include "stdio.h"
#include <stdlib.h>
#include <math.h>
#include "Timer.h"
#include "key.h"
#include "UART.h"

typedef struct
{
	uint8_t reserved;   // 保留（原电机/传感器标志位已移除）
	uint8_t JDQ;
	uint8_t pan;		//旋转标志位
}Flag_TypedefInit;

typedef struct
{
	uint32_t TimeCount;
	uint8_t  voicetime;
	uint8_t  Key0num;       //题号 1~5
	uint8_t  Key1num;       //1-确定题号 0-不确定
    uint8_t  Key2num;       //棋子 1~10 (1-5黑棋, 6-10白棋)
    uint8_t  Key3num;       //方格 1~9 (按键4)
    uint8_t  Key4num;       //落子使能 0/1 (按键5)
}Pram_TypedefInit;

extern Pram_TypedefInit Param;
extern Flag_TypedefInit Flag;

/* ServoBus 状态标志 */
extern volatile uint8_t  gServoRunning;
extern volatile uint8_t  gServoGroupId;
extern volatile uint16_t gServoRunCount;
extern volatile uint8_t  gServoCompleted;

/* ServoBus 回调 */
void OnActionRun(uint8_t groupNum, uint16_t runCount);
void OnActionStop(void);
void OnActionComplete(uint8_t groupNum, uint16_t runCount);

void task1(void);
void task2(void);
void task3(void);
void task4(void);
void task5(void);
void place_piece(uint8_t piece, uint8_t square, uint8_t squareOffset);
void OLED_show(void);

#endif

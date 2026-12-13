#ifndef __key_H
#define __key_H

#include "mytask.h"

/* 按键宏 */
#define KEY0            0U
#define KEY1            1U
#define KEY2            2U
#define KEY3            3U
#define KEY4            4U

/* 扫描按键 */
void KEY_Scan(void);

/* 检测按键是否短按 */
uint8_t KEY_GetFlag(uint8_t KEYx);

/* 检测按键是否长按 */
uint8_t KEY_GetLongFlag(uint8_t KEYx);

/* 清除所有按键标志位 */
void KEY_Clear(void);

#endif


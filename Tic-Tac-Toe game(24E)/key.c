#include "key.h"

// 按键状态结构体定义
typedef struct
{
	int32_t State;      // 按键当前电平状态：0=按下，1=松开
	int32_t Step;       // 状态机当前步骤
	int32_t Num;        // 消抖&长按计时计数器
	int32_t Flag;       // 短按有效标志
	int32_t LongFlag;   // 长按有效标志
} KEY_TypeDef;        

KEY_TypeDef KEY[5];    // 定义4个按键的状态结构体数组

// 按键扫描函数（需10ms周期调用一次）
void KEY_Scan(void)
{
	// 读取4个按键IO口电平并赋值给对应按键状态
	KEY[0].State = DL_GPIO_readPins(GPIOA, key_key1_PIN) ? 1 : 0;
    KEY[1].State = DL_GPIO_readPins(GPIOA, key_key2_PIN) ? 1 : 0;
    KEY[2].State = DL_GPIO_readPins(GPIOA, key_key3_PIN) ? 1 : 0;
    KEY[3].State = DL_GPIO_readPins(GPIOA, key_key4_PIN) ? 1 : 0;
    KEY[4].State = DL_GPIO_readPins(GPIOB, key_key5_PIN) ? 1 : 0;
    // 循环处理4个按键的状态机
    for (uint8_t i = 0; i < 5; i ++)
    {
        switch (KEY[i].Step)
        {
            // 默认进入状态0：空闲等待按键按下
            default: {
                KEY[i].Step = (KEY[i].State == 0 ? 1 : 0);
            } break;
            
            // 状态1：消抖确认，再次判断是否按下
            case 1: {
                KEY[i].Step = (KEY[i].State == 0 ? 2 : 0);
            } break;
            
            // 状态2：确认按下，判断短按/长按
            case 2: {
                if(KEY[i].State)  // 按键已松开
                {
                    if(KEY[i].Num < 100) KEY[i].Flag = 1;  // 计时短判定为短按
                    
                    KEY[i].Num = 0;          // 计数器清零
                    KEY[i].Step = 0;         // 回到空闲状态
                }
                else  // 按键仍按住
                {
                    if(KEY[i].Num < 200)
                        KEY[i].Num ++;       // 计时累加
                    else
                        KEY[i].LongFlag = 1; // 计时满判定为长按
                }
            } break;
        }
    }
}

// 获取按键短按标志（读取后自动清零，防止重复触发）
uint8_t KEY_GetFlag(uint8_t KEYx)
{
	uint8_t Data = KEY[KEYx].Flag;
	KEY[KEYx].Flag = 0;
	return Data;
}

// 获取按键长按标志（读取后自动清零）
uint8_t KEY_GetLongFlag(uint8_t KEYx)
{
	uint8_t Data = KEY[KEYx].LongFlag;
	KEY[KEYx].LongFlag = 0;
	return Data;
}

// 清除所有按键的短按、长按标志
void KEY_Clear(void)
{
    for (uint8_t i = 0; i < 5; i ++)
    {
        KEY[i].Flag = 0;
        KEY[i].LongFlag = 0;
    }
}
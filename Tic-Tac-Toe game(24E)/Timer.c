#include "Timer.h"

// 定时器0 中断服务函数
void TIMER_0_INST_IRQHandler(void)
{
    switch (DL_TimerG_getPendingInterrupt(TIMER_0_INST))
    {
        case DL_TIMER_IIDX_ZERO:    //10ms 
        KEY_Scan();                 //按键检测      
        if(Flag.JDQ==1)
        {
            if(++Param.TimeCount>20)//0.2s
            {
                Flag.JDQ=0;
                Param.TimeCount=0;
            }
                
        }
        break;
        // 其他中断不管
        default:
            break;
    }
}

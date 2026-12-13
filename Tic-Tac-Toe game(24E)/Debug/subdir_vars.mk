################################################################################
# Automatically-generated file. Do not edit!
################################################################################

SHELL = cmd.exe

# Add inputs and outputs from these tool invocations to the build variables 
SYSCFG_SRCS += \
../mspm0-modules.syscfg 

C_SRCS += \
../ServoBus.c \
../Timer.c \
../UART.c \
../key.c \
../main.c \
./ti_msp_dl_config.c \
C:/ti/mspm0_sdk_2_08_00_04/source/ti/devices/msp/m0p/startup_system_files/ticlang/startup_mspm0g350x_ticlang.c \
../mytask.c \
../tic_tac_toe_ai.c 

GEN_CMDS += \
./device_linker.cmd 

GEN_FILES += \
./device_linker.cmd \
./device.opt \
./ti_msp_dl_config.c 

C_DEPS += \
./ServoBus.d \
./Timer.d \
./UART.d \
./key.d \
./main.d \
./ti_msp_dl_config.d \
./startup_mspm0g350x_ticlang.d \
./mytask.d \
./tic_tac_toe_ai.d 

GEN_OPTS += \
./device.opt 

OBJS += \
./ServoBus.o \
./Timer.o \
./UART.o \
./key.o \
./main.o \
./ti_msp_dl_config.o \
./startup_mspm0g350x_ticlang.o \
./mytask.o \
./tic_tac_toe_ai.o 

GEN_MISC_FILES += \
./device.cmd.genlibs \
./ti_msp_dl_config.h \
./Event.dot 

OBJS__QUOTED += \
"ServoBus.o" \
"Timer.o" \
"UART.o" \
"key.o" \
"main.o" \
"ti_msp_dl_config.o" \
"startup_mspm0g350x_ticlang.o" \
"mytask.o" \
"tic_tac_toe_ai.o" 

GEN_MISC_FILES__QUOTED += \
"device.cmd.genlibs" \
"ti_msp_dl_config.h" \
"Event.dot" 

C_DEPS__QUOTED += \
"ServoBus.d" \
"Timer.d" \
"UART.d" \
"key.d" \
"main.d" \
"ti_msp_dl_config.d" \
"startup_mspm0g350x_ticlang.d" \
"mytask.d" \
"tic_tac_toe_ai.d" 

GEN_FILES__QUOTED += \
"device_linker.cmd" \
"device.opt" \
"ti_msp_dl_config.c" 

C_SRCS__QUOTED += \
"../ServoBus.c" \
"../Timer.c" \
"../UART.c" \
"../key.c" \
"../main.c" \
"./ti_msp_dl_config.c" \
"C:/ti/mspm0_sdk_2_08_00_04/source/ti/devices/msp/m0p/startup_system_files/ticlang/startup_mspm0g350x_ticlang.c" \
"../mytask.c" \
"../tic_tac_toe_ai.c" 

SYSCFG_SRCS__QUOTED += \
"../mspm0-modules.syscfg" 



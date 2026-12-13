################################################################################
# Automatically-generated file. Do not edit!
################################################################################

SHELL = cmd.exe

# Each subdirectory must supply rules for building sources it contributes
%.o: ../%.c $(GEN_OPTS) | $(GEN_FILES) $(GEN_MISC_FILES)
	@echo 'Building file: "$<"'
	@echo 'Invoking: Arm Compiler'
	"C:/ti/ccs2040/ccs/tools/compiler/ti-cgt-armllvm_4.0.4.LTS/bin/tiarmclang.exe" -c @"device.opt"  -march=thumbv6m -mcpu=cortex-m0plus -mfloat-abi=soft -mlittle-endian -mthumb -O0 -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/IMU660RB/Fusion" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/IMU660RB" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/LSM6DSV16X" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/VL53L0X" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/WIT" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/BNO08X_UART_RVC" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/Ultrasonic_GPIO" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/Ultrasonic_Capture" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/OLED_Hardware_I2C" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/OLED_Hardware_SPI" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/OLED_Software_I2C" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/OLED_Software_SPI" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/MPU6050" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Debug" -I"C:/ti/mspm0_sdk_2_08_00_04/source/third_party/CMSIS/Core/Include" -I"C:/ti/mspm0_sdk_2_08_00_04/source" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/MSPM0" -DMOTION_DRIVER_TARGET_MSPM0 -DMPU6050 -D__MSPM0G3507__ -gdwarf-3 -MMD -MP -MF"$(basename $(<F)).d_raw" -MT"$(@)"  $(GEN_OPTS__FLAG) -o"$@" "$<"
	@echo 'Finished building: "$<"'
	@echo ' '

build-1365265972: ../mspm0-modules.syscfg
	@echo 'Building file: "$<"'
	@echo 'Invoking: SysConfig'
	"C:/ti/sysconfig_1.25.0/sysconfig_cli.bat" -s "C:/ti/mspm0_sdk_2_08_00_04/.metadata/product.json" --script "D:/WXL_CCS/Tic-Tac-Toe game(24E)/mspm0-modules.syscfg" -o "." --compiler ticlang
	@echo 'Finished building: "$<"'
	@echo ' '

device_linker.cmd: build-1365265972 ../mspm0-modules.syscfg
device.opt: build-1365265972
device.cmd.genlibs: build-1365265972
ti_msp_dl_config.c: build-1365265972
ti_msp_dl_config.h: build-1365265972
Event.dot: build-1365265972

%.o: ./%.c $(GEN_OPTS) | $(GEN_FILES) $(GEN_MISC_FILES)
	@echo 'Building file: "$<"'
	@echo 'Invoking: Arm Compiler'
	"C:/ti/ccs2040/ccs/tools/compiler/ti-cgt-armllvm_4.0.4.LTS/bin/tiarmclang.exe" -c @"device.opt"  -march=thumbv6m -mcpu=cortex-m0plus -mfloat-abi=soft -mlittle-endian -mthumb -O0 -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/IMU660RB/Fusion" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/IMU660RB" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/LSM6DSV16X" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/VL53L0X" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/WIT" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/BNO08X_UART_RVC" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/Ultrasonic_GPIO" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/Ultrasonic_Capture" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/OLED_Hardware_I2C" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/OLED_Hardware_SPI" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/OLED_Software_I2C" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/OLED_Software_SPI" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/MPU6050" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Debug" -I"C:/ti/mspm0_sdk_2_08_00_04/source/third_party/CMSIS/Core/Include" -I"C:/ti/mspm0_sdk_2_08_00_04/source" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/MSPM0" -DMOTION_DRIVER_TARGET_MSPM0 -DMPU6050 -D__MSPM0G3507__ -gdwarf-3 -MMD -MP -MF"$(basename $(<F)).d_raw" -MT"$(@)"  $(GEN_OPTS__FLAG) -o"$@" "$<"
	@echo 'Finished building: "$<"'
	@echo ' '

startup_mspm0g350x_ticlang.o: C:/ti/mspm0_sdk_2_08_00_04/source/ti/devices/msp/m0p/startup_system_files/ticlang/startup_mspm0g350x_ticlang.c $(GEN_OPTS) | $(GEN_FILES) $(GEN_MISC_FILES)
	@echo 'Building file: "$<"'
	@echo 'Invoking: Arm Compiler'
	"C:/ti/ccs2040/ccs/tools/compiler/ti-cgt-armllvm_4.0.4.LTS/bin/tiarmclang.exe" -c @"device.opt"  -march=thumbv6m -mcpu=cortex-m0plus -mfloat-abi=soft -mlittle-endian -mthumb -O0 -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/IMU660RB/Fusion" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/IMU660RB" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/LSM6DSV16X" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/VL53L0X" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/WIT" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/BNO08X_UART_RVC" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/Ultrasonic_GPIO" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/Ultrasonic_Capture" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/OLED_Hardware_I2C" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/OLED_Hardware_SPI" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/OLED_Software_I2C" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/OLED_Software_SPI" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/MPU6050" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Debug" -I"C:/ti/mspm0_sdk_2_08_00_04/source/third_party/CMSIS/Core/Include" -I"C:/ti/mspm0_sdk_2_08_00_04/source" -I"D:/WXL_CCS/Tic-Tac-Toe game(24E)/Drivers/MSPM0" -DMOTION_DRIVER_TARGET_MSPM0 -DMPU6050 -D__MSPM0G3507__ -gdwarf-3 -MMD -MP -MF"$(basename $(<F)).d_raw" -MT"$(@)"  $(GEN_OPTS__FLAG) -o"$@" "$<"
	@echo 'Finished building: "$<"'
	@echo ' '



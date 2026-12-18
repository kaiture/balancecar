#ifndef BALANCE_APP_H
#define BALANCE_APP_H

#include "stm32f1xx_hal.h"

HAL_StatusTypeDef Balance_Start(void);
void Balance_Poll(void);

#endif

#ifndef BALANCE_CONFIG_H
#define BALANCE_CONFIG_H

/* Commission the wheels and IMU before allowing PB1 to arm the controller. */
#define BALANCE_OUTPUT_ENABLED       0
#define BALANCE_SPEED_LOOP_ENABLED   0

/* A forward wheel rotation must give a positive count on each wheel. */
#define BALANCE_LEFT_ENCODER_SIGN    1
#define BALANCE_RIGHT_ENCODER_SIGN   1

/* Initial bench values. Tune on the assembled car. */
#define BALANCE_UPRIGHT_DEG          0.0f
#define BALANCE_ANGLE_KP             2.0f
#define BALANCE_ANGLE_KD             0.12f
#define BALANCE_SPEED_KP             0.10f
#define BALANCE_SPEED_KI             0.40f
#define BALANCE_MAX_PWM              35.0f
#define BALANCE_MAX_TARGET_DEG       3.0f
#define BALANCE_ARM_ANGLE_DEG        10.0f
#define BALANCE_TRIP_ANGLE_DEG       30.0f

#endif

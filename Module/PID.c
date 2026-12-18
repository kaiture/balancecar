/* Jiangxie Technology tutorial, 06 controller optimization. */
#include "PID.h"

/* 清除上次运行状态。Kp、Ki、Kd、限幅和输出偏置保留，启停后继续使用已调参数。 */
void PID_Init(PID_t *p)
{
	p->Target = 0;
	p->Actual = 0;
	p->Actual1 = 0;
	p->Out = 0;
	p->Error0 = 0;
	p->Error1 = 0;
	p->ErrorInt = 0;
}

void PID_Update(PID_t *p)
{
	/* 保存前一次误差，再计算本次误差。误差为目标值减实测值。 */
	p->Error1 = p->Error0;
	p->Error0 = p->Target - p->Actual;

	/* 每次调用累加一次误差，并限制积分状态的范围。Ki 为零时清空积分。 */
	if (p->Ki != 0)
	{
		p->ErrorInt += p->Error0;

		if (p->ErrorInt > p->ErrorIntMax) {p->ErrorInt = p->ErrorIntMax;}
		if (p->ErrorInt < p->ErrorIntMin) {p->ErrorInt = p->ErrorIntMin;}
	}
	else
	{
		p->ErrorInt = 0;
	}

	/* D 项使用实际值的变化量，避免目标值变化直接引起微分冲击。
	 * I、D 项采用固定调度周期下的离散形式，公式没有显式乘除 dt。
	 */
	p->Out = p->Kp * p->Error0
		   + p->Ki * p->ErrorInt
//		   + p->Kd * (p->Error0 - p->Error1);
		   - p->Kd * (p->Actual - p->Actual1);

	/* 按输出符号叠加偏置后再限幅。直立环用该偏置补偿电机死区。 */
	if (p->Out > 0) {p->Out += p->OutOffset;}
	if (p->Out < 0) {p->Out -= p->OutOffset;}

	if (p->Out > p->OutMax) {p->Out = p->OutMax;}
	if (p->Out < p->OutMin) {p->Out = p->OutMin;}

	/* 保存本次测量值，供下一次计算 D 项。 */
	p->Actual1 = p->Actual;
}

#include "STC8XXXX.H"
#include <intrins.h>


/*
	Delay function£¬33.1776mhz£¬1us
	Parameters£ºDelay time
	Return value£ºNone
*/
void delayus(unsigned int nn)
{
	unsigned int ii;
	for(ii=0;ii<nn;ii++)
	{
		_nop_();
		_nop_();
		_nop_();
	}
}
/*
	ADCInitialize
	Parameters£º
	Return value£º
*/
void adc_init()
{
	ADCCFG = 0x20;
	ADC_RES = 0;
	ADC_RESL = 0;//Clear result register
	delayus(20);
}

/*
	Read ADC value
	Parameters£ºADCChannel0~14
	Return value£º12 bit ADC value
*/
unsigned int get_adc(unsigned int p)
{
	switch(p)
	{
		case 0 : ADC_CONTR = 0xC0; break;
		case 1 : ADC_CONTR = 0xC1; break;
		case 2 : ADC_CONTR = 0xC2; break;
		case 3 : ADC_CONTR = 0xC3; break;
		case 4 : ADC_CONTR = 0xC4; break;
		case 5 : ADC_CONTR = 0xC5; break;
		case 6 : ADC_CONTR = 0xC6; break;
		case 7 : ADC_CONTR = 0xC7; break;
		case 8 : ADC_CONTR = 0xC8; break;
		case 9 : ADC_CONTR = 0xC9; break;
		case 10: ADC_CONTR = 0XCA; break;
		case 11: ADC_CONTR = 0xCB; break;
		case 12: ADC_CONTR = 0xCC; break;
		case 13: ADC_CONTR = 0xCD; break;
		case 14: ADC_CONTR = 0xCE; break;
		case 15: ADC_CONTR = 0xCF; break;
	}
	delayus(10);
	while(!(ADC_CONTR & 0x20));//Wait for ADC conversion to finish
	ADC_CONTR &= ~0x20;//Disable ADC
	return (ADC_RES * 256 + ADC_RESL);
}
/*
	Calculate temperature from ADC
	Parameters£ºADC value,Error compensation
	Return value£ºTemperature
*/
unsigned int transform(unsigned int adc,double p1,double p2,double p3,double p4)
{
	int temp;
	temp = p1*adc*adc*adc+p2*adc*adc+p3*adc+p4;
	return temp;
}
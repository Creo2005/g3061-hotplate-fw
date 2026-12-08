#include "config.h"
#include "eeprom.h"

//========================================================================
// Function: void	ISP_Disable(void)
// Description: Disable ISP/IAP access.
// Parameters: non.
// Back: non.
// Version: V1.0, 2012-10-22
//========================================================================
void	DisableEEPROM(void)
{
	IAP_CONTR = 0;			//Disable IAP operations
	IAP_CMD   = 0;			//Clear IAP command
	IAP_TRIG  = 0;			//Prevent accidental IAP trigger
	IAP_ADDRH = 0xff;		//Clear high address byte
	IAP_ADDRL = 0xff;		//Clear low address byte, point outside EEPROM to prevent accidental operations
}

//========================================================================
// Function: void EEPROM_Trig(void)
// Description: Trigger EEPROM operation.
// Parameters: none.
// Back: none.
// Version: V1.0, 2014-6-30
//========================================================================
void EEPROM_Trig(void)
{
	F0 = EA;    //Save global interrupt state
	EA = 0;     //Disable interrupts to prevent invalid trigger sequence
	IAP_TRIG = 0x5A;
	IAP_TRIG = 0xA5;                    //Write 5AH then A5H to IAP trigger register every time
																			//IAP command starts immediately after A5H is written
																			//CPU waits for IAP completion before resuming execution¡£
	_nop_();
	_nop_();
	EA = F0;    //Restore global interrupt state
}

//========================================================================
// Function: void EEPROM_read_n(u16 EE_address,u8 *DataAddress,u16 number)
// Description: Read n bytes from specified EEPROM address into buffer.
// Parameters: EE_address:  EEPROM read start address.
//       DataAddress: Destination buffer start address.
//       number:      Number of bytes to read.
// Back: non.
// Version: V1.0, 2012-10-22
//========================================================================
void EEPROM_read_n(u16 EE_address,u8 *DataAddress,u16 number)
{
	IAP_ENABLE();                           //Set wait time and enable IAP; once is sufficient
	IAP_READ();                             //Send byte read command; repeat only if command changes
	do
	{
		IAP_ADDRH = EE_address / 256;       //Write high address byte (repeat only if address changes)
		IAP_ADDRL = EE_address % 256;       //Write low address byte
		EEPROM_Trig();                      //Trigger EEPROM operation
		*DataAddress = IAP_DATA;            //Store read data
		EE_address++;
		DataAddress++;
	}while(--number);

	DisableEEPROM();
}

//========================================================================
// Function: void EEPROM_SectorErase(u16 EE_address)
// Description: Erase EEPROM sector at specified address.
// Parameters: EE_address:  Address of EEPROM sector to erase.
// Back: non.
// Version: V1.0, 2013-5-10
//========================================================================
void EEPROM_SectorErase(u16 EE_address)
{
	IAP_ENABLE();                       //Set wait time and enable IAP; once is sufficient
	IAP_ERASE();                        //Macro: send sector erase command; repeat only if command changes
																			//Sector erase only, no byte erase; 512 bytes per sector¡£
																			//Any byte address within the sector identifies it¡£
	IAP_ADDRH = EE_address / 256;       //Write sector high address byte (repeat only if address changes)
	IAP_ADDRL = EE_address % 256;       //Write sector low address byte
	EEPROM_Trig();                      //Trigger EEPROM operation
	DisableEEPROM();                    //Disable EEPROM operations
}

//========================================================================
// Function: void EEPROM_write_n(u16 EE_address,u8 *DataAddress,u16 number)
// Description: Write n bytes from buffer to specified EEPROM address.
// Parameters: EE_address:  EEPROM write start address.
//       DataAddress: Source buffer start address.
//       number:      Number of bytes to write.
// Back: non.
// Version: V1.0, 2012-10-22
//========================================================================
void EEPROM_write_n(u16 EE_address,u8 *DataAddress,u16 number)
{
	IAP_ENABLE();                       //Set wait time and enable IAP; once is sufficient
	IAP_WRITE();                        //Macro: send byte write command
	do
	{
		IAP_ADDRH = EE_address / 256;     //Write high address byte (repeat only if address changes)
		IAP_ADDRL = EE_address % 256;     //Write low address byte
		IAP_DATA  = *DataAddress;         //Write data to IAP_DATA; repeat only if data changes
		EEPROM_Trig();                    //Trigger EEPROM operation
		EE_address++;                     //Next address
		DataAddress++;                    //Next data byte
	}while(--number);                   //Until finished
	DisableEEPROM();
}


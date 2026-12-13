#ifndef PC_REMOTE_H
#define PC_REMOTE_H

#include <stdint.h>

void PcRemote_Init(void);
void PcRemote_RxByteISR(uint8_t byte);
void PcRemote_Tick(uint32_t now_ms);
void PcRemote_SendStatus(void);

#endif /* PC_REMOTE_H */

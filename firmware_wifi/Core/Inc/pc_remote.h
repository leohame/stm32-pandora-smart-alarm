#ifndef PC_REMOTE_H
#define PC_REMOTE_H

#include <stdint.h>
#include <stddef.h>

void PcRemote_Init(void);
void PcRemote_RxByteISR(uint8_t byte);
void PcRemote_Tick(uint32_t now_ms);
void PcRemote_SendStatus(void);

/* Shared helpers for USB serial and Wi-Fi HTTP API */
void PcRemote_ExecuteLine(char *line, uint32_t now_ms);
void PcRemote_ExecuteRemote(char *line, uint32_t now_ms);
void PcRemote_FormatStatusJson(char *out, size_t max_len);

#endif /* PC_REMOTE_H */

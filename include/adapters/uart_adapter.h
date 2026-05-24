#ifndef OTSL_UART_ADAPTER_H
#define OTSL_UART_ADAPTER_H

#include <stdint.h>

int uart_adapter_init(void);
int uart_adapter_send(const uint8_t *frame, int len);

#endif

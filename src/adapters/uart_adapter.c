#define MODULE_NAME "PROTO_UART"
#include "adapters/uart_adapter.h"
int uart_adapter_init(void) { return 0; }
int uart_adapter_send(const uint8_t *frame, int len) { (void)frame; (void)len; return -1; }

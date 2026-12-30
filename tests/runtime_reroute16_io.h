#ifndef LAB_RUNTIME_REROUTE16_IO_H
#define LAB_RUNTIME_REROUTE16_IO_H
#include "host.h"
void migration_io_register(void);
void migration_io_open(void);
void migration_io_write(Cpu *cpu);
void migration_io_read(Cpu *cpu);
void migration_io_close(void);
#endif

#pragma once
typedef void* WDFDEVICE;
typedef void* WDFQUEUE;
typedef void* WDFMEMORY;
typedef void* WDFDRIVER;
typedef void* WDFSPINLOCK;
typedef void* WDFREQUEST;
typedef void* WDFFILEOBJECT;
typedef void* WDFTIMER;
typedef void* WDFOBJECT;
typedef void EVT_WDF_DRIVER_DEVICE_ADD(void);
typedef void EVT_WDF_OBJECT_CONTEXT_CLEANUP(void);
typedef void EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL(void);
typedef void EVT_WDF_IO_QUEUE_IO_CANCELED_ON_QUEUE(void);
typedef void EVT_WDF_TIMER(void);
#define WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(type,name)

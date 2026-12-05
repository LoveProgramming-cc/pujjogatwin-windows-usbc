#include <ntddk.h>
#include <wdf.h>
#include <acpiioct.h>

// Pujjogatwin firmware maps C0/C1 to PMC USB2 and USB3 port pairs 1/1 and 2/2.
// All EC transfers below are read-only and use the existing bus driver's lock.
enum ROUTE { Unknown, Empty, Normal, Flipped, Other };
typedef struct {
    enum ROUTE Applied, Candidate;
    ULONG Stable, Attempts, WaitTicks, MissedSamples;
    NTSTATUS LastResult, LastEcStatus;
    ULONG LastReply;
} PORT_STATE;

enum { PortCount = 2 };
typedef struct {
    WDFTIMER Timer;
    volatile LONG Running;
    PORT_STATE Ports[PortCount];
} DEVICE_CONTEXT;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(DEVICE_CONTEXT, Ctx)
DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD AddDevice;
EVT_WDF_DEVICE_D0_ENTRY EnterD0;
EVT_WDF_DEVICE_D0_EXIT ExitD0;
EVT_WDF_TIMER Poll;

static BOOLEAN BoardMatches(void) {
    RTL_QUERY_REGISTRY_TABLE q[2] = {0};
    WCHAR buffer[64] = {0};
    UNICODE_STRING name, board = RTL_CONSTANT_STRING(L"Pujjogatwin");
    RtlInitEmptyUnicodeString(&name,buffer,sizeof(buffer));
    q[0].Flags = RTL_QUERY_REGISTRY_DIRECT | RTL_QUERY_REGISTRY_TYPECHECK;
    q[0].DefaultType = REG_SZ << RTL_QUERY_REGISTRY_TYPECHECK_SHIFT;
    q[0].Name = L"SystemProductName";
    q[0].EntryContext = &name;
    return NT_SUCCESS(RtlQueryRegistryValues(RTL_REGISTRY_ABSOLUTE,
        L"\\Registry\\Machine\\HARDWARE\\DESCRIPTION\\System\\BIOS",q,NULL,NULL))
        && RtlEqualUnicodeString(&name,&board,TRUE);
}

typedef struct {
    ULONG Version, Command, OutSize, InSize, Result;
    UCHAR Data[36];
} EC_MESSAGE;

static NTSTATUS EcRead(WDFIOTARGET target, UCHAR port, ULONG cmd, ULONG version,
                       ULONG requestSize, UCHAR *bytes, ULONG length) {
    EC_MESSAGE in = {0}, out = {0};
    WDF_MEMORY_DESCRIPTOR req, res;
    WDF_REQUEST_SEND_OPTIONS opt;
    ULONG_PTR used = 0;
    NTSTATUS status;
    in.Version=version; in.Command=cmd; in.OutSize=requestSize; in.InSize=length;
    in.Data[0]=port; // EC connector index. The other input bytes request no role/mux changes.
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&req,&in,FIELD_OFFSET(EC_MESSAGE,Data)+requestSize);
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&res,&out,FIELD_OFFSET(EC_MESSAGE,Data)+length);
    WDF_REQUEST_SEND_OPTIONS_INIT(&opt,WDF_REQUEST_SEND_OPTION_TIMEOUT);
    WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(&opt,WDF_REL_TIMEOUT_IN_MS(800));
    // CrosEcBus yields to its kernel clients. Back off on a busy bus and retry
    // the read that failed, without replaying the other EC command.
    for (ULONG attempt=0; ; ++attempt) {
        status=WdfIoTargetSendIoctlSynchronously(target,NULL,
            CTL_CODE(0x80ec,0x801,METHOD_BUFFERED,FILE_READ_DATA|FILE_WRITE_DATA),
            &req,&res,&opt,&used);
        if (status!=STATUS_RETRY || attempt==3) break;
        LARGE_INTEGER delay;
        delay.QuadPart=-10000LL*(13+17*attempt);
        KeDelayExecutionThread(KernelMode,FALSE,&delay);
    }
    if (!NT_SUCCESS(status)) return status;
    if (used != FIELD_OFFSET(EC_MESSAGE,Data)+length || out.Result) return STATUS_DATA_ERROR;
    RtlCopyMemory(bytes,out.Data,length);
    return STATUS_SUCCESS;
}

static NTSTATUS ReadRoute(WDFDEVICE dev, UCHAR port, enum ROUTE *route) {
    WDFIOTARGET target;
    WDF_IO_TARGET_OPEN_PARAMS open;
    UNICODE_STRING path=RTL_CONSTANT_STRING(L"\\Device\\CrosEC");
    UCHAR pd[35], mux=0;
    NTSTATUS status=WdfIoTargetCreate(dev,WDF_NO_OBJECT_ATTRIBUTES,&target);
    if (!NT_SUCCESS(status)) return status;
    WDF_IO_TARGET_OPEN_PARAMS_INIT_OPEN_BY_NAME(&open,&path,GENERIC_READ|GENERIC_WRITE);
    open.ShareAccess=FILE_SHARE_READ|FILE_SHARE_WRITE;
    status=WdfIoTargetOpen(target,&open);
    if (NT_SUCCESS(status)) {
        status=EcRead(target,port,0x101,1,4,pd,sizeof(pd));
        if (NT_SUCCESS(status)) {
            if (!(pd[0]&2)) *route=Empty;
            else if ((pd[1]&3)!=3 || pd[2]>1) *route=Other;
            else {
                status=EcRead(target,port,0x11a,0,1,&mux,1);
                if (NT_SUCCESS(status)) {
                    if (mux==(pd[2]?5:1)) *route=pd[2]?Flipped:Normal;
                    else *route=Other; // Alternate modes and transitions belong to firmware.
                }
            }
        }
        WdfIoTargetClose(target);
    }
    WdfObjectDelete(target);
    return status;
}

// Use the serialized firmware method on this PMC PDO. No raw MMIO or general-purpose interface.
static NTSTATUS SetRoute(WDFDEVICE dev, UCHAR port, enum ROUTE route, ULONG *reply) {
    ULONG input[32]={0}, output[64]={0}, args[7]={0xa7,0,2,0,0,0,0};
    PACPI_EVAL_INPUT_BUFFER_COMPLEX in=(PVOID)input;
    PACPI_EVAL_OUTPUT_BUFFER out=(PVOID)output;
    PACPI_METHOD_ARGUMENT arg;
    WDF_MEMORY_DESCRIPTOR req,res;
    ULONG_PTR used=0;
    ULONG i, size;
    NTSTATUS status;
    const ULONG pmcPort = port + 1;
    // Both port numbers are one-based in the PMC connect/disconnect message.
    args[3] = (pmcPort << 8) | (pmcPort << 4);
    if (route == Empty) args[3] |= 1;
    if (route == Flipped) args[3] |= (1u << 13) | (1u << 14);
    in->Signature=ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE;
    RtlCopyMemory(in->MethodName,"IPCS",4);
    in->ArgumentCount=7;
    arg=in->Argument;
    for (i=0;i<7;i++) {
        ACPI_METHOD_SET_ARGUMENT_INTEGER(arg,args[i]);
        arg=ACPI_METHOD_NEXT_ARGUMENT(arg);
    }
    size=(ULONG)((PUCHAR)arg-(PUCHAR)in);
    in->Size=size;
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&req,in,size);
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&res,out,sizeof(output));
    *reply=0xffffffff;
    status=WdfIoTargetSendIoctlSynchronously(WdfDeviceGetIoTarget(dev),NULL,
                IOCTL_ACPI_EVAL_METHOD,&req,&res,NULL,&used);
    if (!NT_SUCCESS(status)) return status;
    if (used>sizeof(output) || used<FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER,Argument) ||
        out->Length>used || out->Signature!=ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE) return STATUS_DATA_ERROR;
    arg=out->Argument;
    PUCHAR end=(PUCHAR)out+out->Length;
    if ((PUCHAR)arg+4>end) return STATUS_DATA_ERROR;
    if (out->Count==1 && arg->Type==ACPI_METHOD_ARGUMENT_PACKAGE) {
        if ((PUCHAR)arg->Data+arg->DataLength>end) return STATUS_DATA_ERROR;
        end=(PUCHAR)arg->Data+arg->DataLength; arg=(PVOID)arg->Data;
    } else if (out->Count!=5) return STATUS_DATA_ERROR;
    for (i=0;i<2;i++) {
        if ((PUCHAR)arg+8>end || arg->Type!=ACPI_METHOD_ARGUMENT_INTEGER ||
            (arg->DataLength!=4 && arg->DataLength!=8) ||
            (PUCHAR)arg->Data+arg->DataLength>end) return STATUS_DATA_ERROR;
        if (i==0 && arg->Argument!=0) return STATUS_IO_DEVICE_ERROR;
        if (i==1) *reply=arg->Argument;
        arg=ACPI_METHOD_NEXT_ARGUMENT(arg);
    }
    return (*reply & 0x10000)?STATUS_DEVICE_NOT_READY:STATUS_SUCCESS;
}

static void Record(WDFDEVICE dev, UCHAR port, NTSTATUS status, ULONG reply) {
    PORT_STATE *ctx=&Ctx(dev)->Ports[port];
    WDFKEY key;
    static const UNICODE_STRING names[PortCount][4] = {
        { RTL_CONSTANT_STRING(L"C0Observed"), RTL_CONSTANT_STRING(L"C0Applied"),
          RTL_CONSTANT_STRING(L"C0Status"), RTL_CONSTANT_STRING(L"C0PmcReply") },
        { RTL_CONSTANT_STRING(L"C1Observed"), RTL_CONSTANT_STRING(L"C1Applied"),
          RTL_CONSTANT_STRING(L"C1Status"), RTL_CONSTANT_STRING(L"C1PmcReply") }
    };
    if (NT_SUCCESS(WdfDeviceOpenRegistryKey(dev,PLUGPLAY_REGKEY_DEVICE,KEY_SET_VALUE,
                                            WDF_NO_OBJECT_ATTRIBUTES,&key))) {
        WdfRegistryAssignULong(key,&names[port][0],ctx->Candidate);
        WdfRegistryAssignULong(key,&names[port][1],ctx->Applied);
        WdfRegistryAssignULong(key,&names[port][2],(ULONG)status);
        WdfRegistryAssignULong(key,&names[port][3],reply);
        WdfRegistryClose(key);
    }
}

static void UpdatePort(WDFDEVICE dev, UCHAR port) {
    PORT_STATE *ctx=&Ctx(dev)->Ports[port];
    enum ROUTE state=Unknown;
    NTSTATUS status=ReadRoute(dev,port,&state);
    ULONG reply=ctx->LastReply;
    BOOLEAN report=FALSE;
    // Preserve a recent observation over a transient EC busy return. Re-arm
    // debounce after repeated misses and report sustained read failures.
    if (status==STATUS_RETRY && ctx->MissedSamples<2) {
        ctx->MissedSamples++;
        return;
    }
    if (NT_SUCCESS(status)) ctx->MissedSamples=0;
    if (status!=ctx->LastEcStatus) { ctx->LastEcStatus=status; report=TRUE; }
    if (NT_SUCCESS(status)) {
        if (state!=ctx->Candidate) {
            ctx->Candidate=state; ctx->Stable=0; ctx->Attempts=0; ctx->WaitTicks=0; report=TRUE;
        } else if (ctx->Stable<2) ctx->Stable++;
        if (ctx->Stable>=1 && state!=ctx->Applied) {
            if (state==Other) { ctx->Applied=Other; report=TRUE; }
            else if (ctx->WaitTicks) ctx->WaitTicks--;
            else if (ctx->Attempts<3) {
                // If a fast reversal was sampled without seeing detach, clear the old route first.
                if ((ctx->Applied==Normal && state==Flipped) ||
                    (ctx->Applied==Flipped && state==Normal)) {
                    status=SetRoute(dev,port,Empty,&reply);
                    if (NT_SUCCESS(status)) ctx->Applied=Empty;
                }
                if (NT_SUCCESS(status)) status=SetRoute(dev,port,state,&reply);
                if (NT_SUCCESS(status)) ctx->Applied=state;
                ctx->Attempts++; ctx->WaitTicks=3; report=TRUE;
            }
        }
    } else { ctx->Stable=0; }
    if (report) {
        ctx->LastResult=status; ctx->LastReply=reply;
        Record(dev,port,status,reply);
    }
}

void Poll(WDFTIMER timer) {
    WDFDEVICE dev=(WDFDEVICE)WdfTimerGetParentObject(timer);
    DEVICE_CONTEXT *ctx=Ctx(dev);
    for (UCHAR port=0; port<PortCount; ++port) {
        if (!InterlockedCompareExchange(&ctx->Running,1,1)) return;
        UpdatePort(dev,port);
    }
    if (InterlockedCompareExchange(&ctx->Running,1,1))
        WdfTimerStart(timer,WDF_REL_TIMEOUT_IN_MS(500));
}

NTSTATUS EnterD0(WDFDEVICE dev,WDF_POWER_DEVICE_STATE previous) {
    DEVICE_CONTEXT *ctx=Ctx(dev);
    UNREFERENCED_PARAMETER(previous);
    RtlZeroMemory(ctx->Ports,sizeof(ctx->Ports));
    for (UCHAR port=0; port<PortCount; ++port) {
        ctx->Ports[port].LastResult=STATUS_PENDING;
        ctx->Ports[port].LastEcStatus=STATUS_PENDING;
        ctx->Ports[port].LastReply=0xffffffff;
    }
    InterlockedExchange(&ctx->Running,1);
    WdfTimerStart(ctx->Timer,WDF_REL_TIMEOUT_IN_MS(500));
    return STATUS_SUCCESS;
}
NTSTATUS ExitD0(WDFDEVICE dev,WDF_POWER_DEVICE_STATE next) {
    DEVICE_CONTEXT *ctx=Ctx(dev);
    UNREFERENCED_PARAMETER(next);
    InterlockedExchange(&ctx->Running,0);
    WdfTimerStop(ctx->Timer,TRUE);
    return STATUS_SUCCESS;
}
NTSTATUS AddDevice(WDFDRIVER driver,PWDFDEVICE_INIT init) {
    WDF_PNPPOWER_EVENT_CALLBACKS power;
    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_TIMER_CONFIG timer;
    WDFDEVICE dev;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(driver);
    if (!BoardMatches()) return STATUS_NOT_SUPPORTED;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&power);
    power.EvtDeviceD0Entry=EnterD0;power.EvtDeviceD0Exit=ExitD0;
    WdfDeviceInitSetPnpPowerEventCallbacks(init,&power);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs,DEVICE_CONTEXT);
    status=WdfDeviceCreate(&init,&attrs,&dev);
    if (!NT_SUCCESS(status)) return status;
    WDF_TIMER_CONFIG_INIT(&timer,Poll);
    timer.AutomaticSerialization=FALSE;
    WDF_OBJECT_ATTRIBUTES_INIT(&attrs);
    attrs.ParentObject=dev;attrs.ExecutionLevel=WdfExecutionLevelPassive;
    return WdfTimerCreate(&timer,&attrs,&Ctx(dev)->Timer);
}
NTSTATUS DriverEntry(PDRIVER_OBJECT obj,PUNICODE_STRING path) {
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config,AddDevice);
    return WdfDriverCreate(obj,path,WDF_NO_OBJECT_ATTRIBUTES,&config,WDF_NO_HANDLE);
}

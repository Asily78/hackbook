/* The part of libdrm's interface that Mesa uses, for the libdrm.so of the image */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <drm/drm.h>
#include <drm/drm_mode.h>
#ifdef __cplusplus
extern "C" {
#endif
#define DRM_MAX_MINOR 64
#define DRM_IOCTL_NR(n) _IOC_NR(n)
#define DRM_NODE_PRIMARY 0
#define DRM_NODE_CONTROL 1
#define DRM_NODE_RENDER 2
#define DRM_NODE_MAX 3
#define DRM_BUS_PCI 0
#define DRM_BUS_USB 1
#define DRM_BUS_PLATFORM 2
#define DRM_BUS_HOST1X 3
#define DRM_BUS_FAUX 4
#define DRM_DEVICE_GET_PCI_REVISION (1 << 0)
#define DRM_PLATFORM_DEVICE_NAME_LEN 512
typedef struct _drmVersion {
	int version_major, version_minor, version_patchlevel;
	int name_len; char *name;
	int date_len; char *date;
	int desc_len; char *desc;
} drmVersion, *drmVersionPtr;
typedef struct _drmPciBusInfo { uint16_t domain; uint8_t bus, dev, func; } drmPciBusInfo, *drmPciBusInfoPtr;
typedef struct _drmPciDeviceInfo { uint16_t vendor_id, device_id, subvendor_id, subdevice_id; uint8_t revision_id; } drmPciDeviceInfo, *drmPciDeviceInfoPtr;
typedef struct _drmUsbBusInfo { uint8_t bus, dev; } drmUsbBusInfo, *drmUsbBusInfoPtr;
typedef struct _drmUsbDeviceInfo { uint16_t vendor, product; } drmUsbDeviceInfo, *drmUsbDeviceInfoPtr;
typedef struct _drmPlatformBusInfo { char fullname[DRM_PLATFORM_DEVICE_NAME_LEN]; } drmPlatformBusInfo, *drmPlatformBusInfoPtr;
typedef struct _drmPlatformDeviceInfo { char **compatible; } drmPlatformDeviceInfo, *drmPlatformDeviceInfoPtr;
typedef struct _drmDevice {
	char **nodes;
	int available_nodes;
	int bustype;
	union { drmPciBusInfoPtr pci; drmUsbBusInfoPtr usb; drmPlatformBusInfoPtr platform; void *host1x; } businfo;
	union { drmPciDeviceInfoPtr pci; drmUsbDeviceInfoPtr usb; drmPlatformDeviceInfoPtr platform; void *host1x; } deviceinfo;
} drmDevice, *drmDevicePtr;
int drmIoctl(int fd, unsigned long request, void *arg);
drmVersionPtr drmGetVersion(int fd);
void drmFreeVersion(drmVersionPtr);
int drmGetCap(int fd, uint64_t capability, uint64_t *value);
int drmSetClientCap(int fd, uint64_t capability, uint64_t value);
int drmGetDevice(int fd, drmDevicePtr *device);
int drmGetDevice2(int fd, uint32_t flags, drmDevicePtr *device);
int drmGetDevices2(uint32_t flags, drmDevicePtr devices[], int max_devices);
int drmGetDeviceFromDevId(dev_t dev_id, uint32_t flags, drmDevicePtr *device);
void drmFreeDevice(drmDevicePtr *device);
int drmDevicesEqual(drmDevicePtr a, drmDevicePtr b);
void drmFreeDevices(drmDevicePtr devices[], int count);
int drmGetNodeTypeFromFd(int fd);
char *drmGetRenderDeviceNameFromFd(int fd);
int drmPrimeHandleToFD(int fd, uint32_t handle, uint32_t flags, int *prime_fd);
int drmPrimeFDToHandle(int fd, int prime_fd, uint32_t *handle);
int drmCloseBufferHandle(int fd, uint32_t handle);
int drmSyncobjCreate(int fd, uint32_t flags, uint32_t *handle);
int drmSyncobjDestroy(int fd, uint32_t handle);
int drmSyncobjHandleToFD(int fd, uint32_t handle, int *obj_fd);
int drmSyncobjFDToHandle(int fd, int obj_fd, uint32_t *handle);
int drmSyncobjImportSyncFile(int fd, uint32_t handle, int sync_file_fd);
int drmSyncobjExportSyncFile(int fd, uint32_t handle, int *sync_file_fd);
int drmSyncobjWait(int fd, uint32_t *handles, unsigned num_handles, int64_t timeout_nsec, unsigned flags, uint32_t *first_signaled);
int drmSyncobjReset(int fd, const uint32_t *handles, uint32_t handle_count);
int drmSyncobjSignal(int fd, const uint32_t *handles, uint32_t handle_count);
int drmSyncobjTimelineSignal(int fd, const uint32_t *handles, uint64_t *points, uint32_t handle_count);
int drmSyncobjTimelineWait(int fd, uint32_t *handles, uint64_t *points, unsigned num_handles, int64_t timeout_nsec, unsigned flags, uint32_t *first_signaled);
int drmSyncobjQuery(int fd, uint32_t *handles, uint64_t *points, uint32_t handle_count);
int drmSyncobjQuery2(int fd, uint32_t *handles, uint64_t *points, uint32_t handle_count, uint32_t flags);
int drmSyncobjTransfer(int fd, uint32_t dst_handle, uint64_t dst_point, uint32_t src_handle, uint64_t src_point, uint32_t flags);
#ifdef __cplusplus
}
#endif

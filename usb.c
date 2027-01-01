//              ---- usb.c ----
// this source code (making up part of the library for USB drivers)
// is copyright 2026-2027 Scott Parlane
// SPDX-License-Identifier: LGPL-3.0-only

#include "stdlib.h"
#include "string.h"
#include "sys/os.h"
#include "usb/usb.h"

#define CONTROL_TIME 5000 // ms
#define BUSY_TIME 10 // ms, before asking again

static u32 last_tag = 0x80000000; // (ours are from here up, so that they're not one that the driver uses)

bool usb_open(usb_device *device, u32 id, cap_id cap){
	usb_packet ask = { USB_ABOUT, 0 };
	*device = (usb_device){ .id = id, .cap = cap };
	if(!ipc_reply(cap, &ask, sizeof(ask), NULL, 0)){
		return false;
	}
	size_t size;
	do{
		cap_id from = cap;
		size = ipc_recv(&from, &device->about, sizeof(device->about), NULL, 0, true);
	}while(size != 0 && (size != sizeof(device->about) || device->about.header.type != USB_ABOUT));
	return size != 0;
}

void usb_close(usb_device *device){
	if(device->cap.id != 0){
		cap_destroy(device->cap);
	}
	device->cap.id = 0;
}

u8 usb_find_endpoint(const usb_device *device, usb_endpoint_type type, u8 in){
	for(u32 i = 0; i < device->about.endpoints; i++){
		const usb_endpoint *e = &device->about.endpoint[i];
		if(e->type == type && (e->address & USB_IN) == in){
			return e->address;
		}
	}
	return 0;
}

static bool start(const usb_device *device, const usb_transfer *about, const void *data){
	static union {
		usb_transfer transfer;
		char data[sizeof(usb_transfer) + USB_DATA_MAX];
	} p;
	const bool in = ((about->endpoint == 0) ? about->request_type : about->endpoint) & USB_IN;
	const size_t length = in ? 0 : about->length;
	if(device->cap.id == 0 || about->length > USB_DATA_MAX){
		return false;
	}
	p.transfer = *about;
	p.transfer.header = (usb_packet){ USB_TRANSFER, sizeof(p.transfer) - sizeof(usb_packet) + length };
	if(length > 0 && data != NULL){
		memcpy(p.transfer.data, data, length);
	}
	return ipc_reply(device->cap, &p, sizeof(p.transfer) + length, NULL, 0);
}

// (data is where to put what comes, if any does)
static usb_status finish(const usb_device *device, u32 tag, void *data, u32 *length){
	static union {
		usb_answer answer;
		char data[sizeof(usb_answer) + USB_DATA_MAX];
	} p;
	while(1){
		cap_id from = device->cap;
		const size_t size = ipc_recv(&from, &p, sizeof(p), NULL, 0, true);
		if(size == 0){
			return usb_gone;
		}
		if(size < sizeof(p.answer) || p.answer.header.type != USB_TRANSFER || p.answer.tag != tag){
			continue;
		}
		const size_t got = size - sizeof(p.answer);
		if(length != NULL){
			if(data != NULL && got > 0){
				memcpy(data, p.answer.data, (got < *length) ? got : *length);
			}
			*length = p.answer.length;
		}
		return p.answer.status;
	}
}

static usb_status transfer(const usb_device *device, usb_transfer *about, void *data, u32 *length){
	about->tag = ++last_tag;
	about->length = (length != NULL) ? *length : 0;
	if(about->length > USB_DATA_MAX){
		return usb_bad;
	}
	return start(device, about, data) ? finish(device, about->tag, data, length) : usb_gone;
}

usb_status usb_control_transfer(const usb_device *device, u8 request_type, u8 request, u16 value, u16 index, void *data, u32 *length){
	usb_transfer t = { .time = CONTROL_TIME, .request_type = request_type, .request = request, .value = value, .index = index };
	const u32 wanted = (length != NULL) ? *length : 0;
	usb_status status = transfer(device, &t, data, length);
	// (a device's drivers share this endpoint: a keyboard and mouse in one has two, which start at the same time)
	for(u32 waited = 0; status == usb_busy && waited < CONTROL_TIME; waited += BUSY_TIME){
		thread_sleep(BUSY_TIME);
		if(length != NULL){
			*length = wanted;
		}
		status = transfer(device, &t, data, length);
	}
	return status;
}

usb_status usb_data_transfer(const usb_device *device, u8 endpoint, void *data, u32 *length, u32 time){
	usb_transfer t = { .time = time, .endpoint = endpoint };
	return (endpoint != 0) ? transfer(device, &t, data, length) : usb_bad;
}

bool usb_start_control(const usb_device *device, u32 tag, u8 request_type, u8 request, u16 value, u16 index, const void *data, u32 length){
	const usb_transfer t = { .tag = tag, .time = CONTROL_TIME, .request_type = request_type, .request = request, .value = value,
		.index = index, .length = length };
	return start(device, &t, data);
}

bool usb_start_read(const usb_device *device, u32 tag, u8 endpoint, u32 length){
	const usb_transfer t = { .tag = tag, .endpoint = endpoint, .length = length };
	return start(device, &t, NULL);
}

/****************************************************************************
 *
 * Copyright 2025 Samsung Electronics All Rights Reserved.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing,
 * software distributed under the License is distributed on an
 * "AS IS" BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND,
 * either express or implied. See the License for the specific
 * language governing permissions and limitations under the License.
 *
 ****************************************************************************/

#include <fcntl.h>
#include <errno.h>
#include "mqueue.h"
#include <pthread.h>
#include <sys/ioctl.h>
#include "CSIPacketReceiver.h"
#include <tinyara/wifi_csi/wifi_csi.h>
#include <tinyara/config.h>

#define RCVR_TH_NAME "csifw_data_receiver_th"
#define MAX_CONSECUTIVE_FAILURES 50

/* FD open-close operation functions */
static inline CSIFW_RES open_driver(int *fd)
{
  *fd = open(CONFIG_WIFICSI_CUSTOM_DEV_PATH, O_RDONLY);
  if (*fd < 0) {
    CSIFW_LOGE("Failed to open device path : %s errno : %d", CONFIG_WIFICSI_CUSTOM_DEV_PATH, get_errno());
    return CSIFW_ERROR;
  }
  return CSIFW_OK;
}

static inline void close_driver(int fd)
{
  close(fd);
}

static inline u64 get_monotonic_time_ms(void)
{
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
    CSIFW_LOGE("Failed to get monotonic time - errno: %d (%s)", get_errno(), strerror(get_errno()));
		return 0;
	}
  return (u64)ts.tv_sec * 1000ULL + ts.tv_nsec / 1000000ULL;
}

static int readCSIData(int fd, unsigned char *buf, int size)
{
	int err = 0;
	csi_driver_buffer_args_t buf_args;
	buf_args.buflen = size;
	buf_args.buffer = buf;
	err = ioctl(fd, CSIIOC_GET_DATA, (unsigned long)&buf_args);
	if (err <= OK) {
		CSIFW_LOGE("IOCTL CSIIOC_GET_DATA failed - fd: %d, errno: %d (%s)", fd, get_errno(), strerror(get_errno()));
	}
	return err;
}

static void *dataReceiverThread(void *vargp)
{
	CSIFW_LOGV;
	csifw_context_t *p_csifw_ctx = get_csifw_context();
	if (!p_csifw_ctx) {
		CSIFW_LOGE("Invalid context pointer (NULL)");
		CSIFW_LOGX;
		return NULL;
	}

	int len;
	int prio;
	ssize_t size;
	u64 current_time;
	int timeout_count = 0;
	struct wifi_csi_msg_s msg;
	int consecutive_failures = 0;
	struct timespec st_time = {0,};
	bool last_data_read_status = false;
	u64 last_data_read_timestamp_ms = 0;
	int fd = p_csifw_ctx->data_receiver_fd;
	mqd_t mq_handle = p_csifw_ctx->mq_handle;
	unsigned char *get_data_buffptr = p_csifw_ctx->get_data_buffptr;
	#ifdef CONFIG_CSI_PACKET_MONITORING
	unsigned int packets_recv_per_second = 0;
	u64 prev_time = 0;
	#endif

	while (!p_csifw_ctx->data_receiver_thread_stop) {
		current_time = get_monotonic_time_ms();
		if ((last_data_read_timestamp_ms == 0) ||
		   (current_time - last_data_read_timestamp_ms >= p_csifw_ctx->csi_interval) ||
		   (last_data_read_status == false)) {
			last_data_read_status = false;
			last_data_read_timestamp_ms = current_time;
			#ifdef CONFIG_CSI_PACKET_MONITORING
			CSIFW_LOGI("Reading event from MQ %llu", current_time);
			#endif
			clock_gettime(CLOCK_REALTIME, &st_time);
			st_time.tv_sec += 1;
			size = mq_timedreceive(mq_handle, (char *)&msg, sizeof(msg), &prio, &st_time);
			if (size >= 0) {
				CSIFW_LOGD("Message received - msgId: %d, data_len: %d, size: %zd", msg.msgId, msg.data_len, size);
				switch (msg.msgId) {
				case CSI_MSG_DATA_READY_CB:
					len = readCSIData(fd, get_data_buffptr, CSIFW_MAX_RAW_BUFF_LEN);
					current_time = get_monotonic_time_ms();
					#ifdef CONFIG_CSI_PACKET_MONITORING
					/* ToDo: As it is separate configuration, it will be better to use a separate tag so that these can be parsed specifically in log file.
					In case LOGI and LOGD are required, these should be outside CONFIG_CSI_PACKET_MONITORING */
					CSIFW_LOGI("CSI Data read completed:%llu", current_time);
					#endif
					if (len <= 0) {
						consecutive_failures++;
						CSIFW_LOGE("Skipping packet: error: %d", len);
						if (consecutive_failures >= MAX_CONSECUTIVE_FAILURES) {
							CSIFW_LOGE("CRITICAL: %d consecutive readCSIData failures detected!", consecutive_failures);
							p_csifw_ctx->CSI_DataCallback(CSIFW_ERROR_DATA_NOT_AVAILABLE, 0, NULL);
							consecutive_failures = 0;
							timeout_count = 0;
						}
					}else {
						consecutive_failures = 0;
						timeout_count = 0;
						last_data_read_status = true;

						#ifdef CONFIG_CSI_PACKET_MONITORING
						packets_recv_per_second++;
						if (prev_time == 0) {
							prev_time = current_time;
						} else if (current_time - prev_time >= 1000) {
							CSIFW_LOGD("CSI Packets/sec: %u (interval: %ums, expected: ~%u)",
									packets_recv_per_second, p_csifw_ctx->csi_interval,
									1000 / p_csifw_ctx->csi_interval);
							packets_recv_per_second = 0;
							prev_time = current_time;
						}
						#endif

						#if defined(CONFIG_BK_WIFI_CSI_ADAPTER)
							/* Beken driver already includes the CSI header in the length*/
							p_csifw_ctx->CSI_DataCallback(CSIFW_OK, len, get_data_buffptr);
						#else
							/* RTL8730E driver returns length without the CSI header*/
							p_csifw_ctx->CSI_DataCallback(CSIFW_OK, len + CSIFW_RTK_CSI_HEADER_LEN, get_data_buffptr);
						#endif
					}
					break;

				case CSI_MSG_ERROR:
					CSIFW_LOGE("CSI_MSG_ERROR received");
					break;

				default:
					CSIFW_LOGE("Received unknown message ID: %d", msg.msgId);
					break;
				}
			} else if (size == -1) {
				CSIFW_LOGE("MQ returned %zd || errno: %d (%s)", size, errno, strerror(errno));
				if (errno == ETIMEDOUT) {
					timeout_count++;
					if (timeout_count >= CONFIG_CSI_DATA_TIMEOUT_SEC) {
						CSIFW_LOGE("CRITICAL: No CSI data for %d seconds", timeout_count);
						timeout_count = 0;
						p_csifw_ctx->CSI_DataCallback(CSIFW_ERROR_DATA_NOT_AVAILABLE, 0, NULL);
					}
				} else {
					consecutive_failures++;
					if (consecutive_failures >= MAX_CONSECUTIVE_FAILURES) {
						CSIFW_LOGE("CRITICAL: %d consecutive failures detected", consecutive_failures);
						consecutive_failures = 0;
						p_csifw_ctx->CSI_DataCallback(CSIFW_INTERNAL_ERROR, 0, NULL);
					}
				}
			}
		} else {
			u64 sleep_time = p_csifw_ctx->csi_interval-(current_time - last_data_read_timestamp_ms);
			if (sleep_time > 0) {
				usleep(sleep_time * 1000); // Convert ms to microseconds
			}
		}
	}
	CSIFW_LOGD("[THREAD] : EXIT");
	CSIFW_LOGX;
	return NULL;
}

CSIFW_RES csi_packet_callback_register(CSIDataListener CSIDataCallback)
{
	CSIFW_LOGV;
	CSIFW_LOGD("Initializing packet receiver with callback: %p", CSIDataCallback);
	csifw_context_t *p_csifw_ctx = get_csifw_context();
	if (!p_csifw_ctx) {
		CSIFW_LOGE("Invalid context pointer (NULL)");
		CSIFW_LOGX;
		return CSIFW_ERROR_NOT_INITIALIZED;
	}
	p_csifw_ctx->CSI_DataCallback = CSIDataCallback;
	p_csifw_ctx->data_receiver_thread_stop = false;
	p_csifw_ctx->mq_handle = (mqd_t) ERROR;
	p_csifw_ctx->get_data_buffptr = NULL;
	CSIFW_LOGD("Packet receiver initialized successfully");
	CSIFW_LOGX;
	return CSIFW_OK;
}

CSIFW_RES csi_packet_receiver_set_csi_config(csi_config_action_t config_action)
{
	CSIFW_LOGV;
	csifw_context_t *p_csifw_ctx = get_csifw_context();
	if (!p_csifw_ctx) {
		CSIFW_LOGE("Invalid context pointer (NULL)");
		CSIFW_LOGX;
		return CSIFW_ERROR_NOT_INITIALIZED;
	}
	int fd;
	CSIFW_RES res = open_driver(&fd);
	if (res != CSIFW_OK) {
		CSIFW_LOGX;
		return res;
	}
	int ret;
	csi_config_args_t config_args;
	config_args.config_action = config_action;
	config_args.config_type = p_csifw_ctx->csi_config;
	config_args.interval = p_csifw_ctx->csi_interval;
	CSIFW_LOGI("Setting CSI config (type: %d, interval: %d)", config_args.config_type, config_args.interval);
	ret = ioctl(fd, CSIIOC_SET_CONFIG, (unsigned long)&config_args);
	if (ret < OK) {
		CSIFW_LOGE("Failed to set CSI config (action: %d, type: %d, interval: %d) - errno: %d (%s)",
                           config_action, config_args.config_type, config_args.interval, get_errno(), strerror(get_errno()));
		res = CSIFW_ERROR;
	} else {
		CSIFW_LOGD("IOCTL : CSIIOC_SET_CONFIG, Success");
	}
	close_driver(fd);
	CSIFW_LOGX;
	return res;
}

CSIFW_RES csi_packet_receiver_change_interval(void)
{
	CSIFW_LOGV;
	csifw_context_t *p_csifw_ctx = get_csifw_context();
	if (!p_csifw_ctx) {
		CSIFW_LOGE("Invalid context pointer (NULL)");
		CSIFW_LOGX;
		return CSIFW_ERROR_NOT_INITIALIZED;
	}
	CSIFW_RES res = CSIFW_OK;
	res = csi_packet_receiver_set_csi_config(CSI_CONFIG_DISABLE);
	if (res != CSIFW_OK) {
		CSIFW_LOGE("Failed to disable CSI configuration - error: %d", res);
		CSIFW_LOGX;
		return res;
	}
	usleep(10000);
	res = csi_packet_receiver_set_csi_config(CSI_CONFIG_ENABLE);
	if (res != CSIFW_OK) {
		CSIFW_LOGE("Failed to enable CSI configuration - error: %d", res);
	}
	CSIFW_LOGX;
	return res;
}

CSIFW_RES csi_packet_receiver_get_mac_addr(csifw_mac_info *mac_info)
{
	CSIFW_LOGV;
	int fd;
	CSIFW_RES res = open_driver(&fd);
	if (res != CSIFW_OK) {
		CSIFW_LOGX;
		return res;
	}
	int ret = ioctl(fd, CSIIOC_GET_MAC_ADDR, (unsigned long)(mac_info));
	if (ret < OK) {
		CSIFW_LOGE("IOCTL : CSIIOC_GET_MAC_ADDR Failed errno: %d (%s)", get_errno(), strerror(get_errno()));
		close_driver(fd);
		CSIFW_LOGX;
		return CSIFW_ERROR;
	}
	close_driver(fd);
	CSIFW_LOGD("MAC address from driver: [%02x:%02x:%02x:%02x:%02x:%02x]",
		   mac_info->mac_addr[0], mac_info->mac_addr[1],
		   mac_info->mac_addr[2], mac_info->mac_addr[3],
		   mac_info->mac_addr[4], mac_info->mac_addr[5]);
	CSIFW_LOGX;
	return CSIFW_OK;
}

CSIFW_RES csi_packet_receiver_start_collect(void)
{
	CSIFW_LOGV;
	CSIFW_RES res = CSIFW_OK;
	csifw_context_t *p_csifw_ctx = get_csifw_context();
	if (!p_csifw_ctx) {
		CSIFW_LOGE("Invalid context pointer (NULL)");
		CSIFW_LOGX;
		return CSIFW_ERROR_NOT_INITIALIZED;
	}

	if (p_csifw_ctx->disable_required) {
		CSIFW_LOGD("WiFi reconnected: Disabling CSI config");
		csi_packet_receiver_set_csi_config(CSI_CONFIG_DISABLE);
		p_csifw_ctx->disable_required = false;
	}
	CSIFW_LOGD("Enabling CSI config");
	res = csi_packet_receiver_set_csi_config(CSI_CONFIG_ENABLE);
	if (res != CSIFW_OK) {
		CSIFW_LOGX;
		return res;
	}
	p_csifw_ctx->data_receiver_thread_stop = false;

	if (!p_csifw_ctx->get_data_buffptr) {
		p_csifw_ctx->get_data_buffptr = (unsigned char *)malloc(CSIFW_MAX_RAW_BUFF_LEN);
		if (!p_csifw_ctx->get_data_buffptr) {
			csi_packet_receiver_set_csi_config(CSI_CONFIG_DISABLE);
			CSIFW_LOGE("Buffer allocation Fail.");
			CSIFW_LOGX;
			return CSIFW_ERROR;
		}
		CSIFW_LOGD("CSI data buffer allocated successfully, size: %d bytes", CSIFW_MAX_RAW_BUFF_LEN);
	}

	pthread_attr_t recv_th_attr;
	if (pthread_attr_init(&recv_th_attr) != 0) {
		CSIFW_LOGE("Failed to initialize receiver thread attributes - errno: %d (%s)", get_errno(), strerror(get_errno()));
		csi_packet_receiver_set_csi_config(CSI_CONFIG_DISABLE);
		free(p_csifw_ctx->get_data_buffptr);
		p_csifw_ctx->get_data_buffptr = NULL;
		CSIFW_LOGX;
		return CSIFW_ERROR;
	}
	if (pthread_attr_setstacksize(&recv_th_attr, (3*1024)) != 0) {
		CSIFW_LOGE("Failed to set receiver thread stack size to 3KB - errno: %d (%s). Proceeding with default stack size.",
			   get_errno(), strerror(get_errno()));
	}
	if (pthread_create(&p_csifw_ctx->csi_data_receiver_th, &recv_th_attr, dataReceiverThread, NULL) != 0) {
		CSIFW_LOGE("Failed to create CSI data receiver thread - errno: %d (%s)", get_errno(), strerror(get_errno()));
		csi_packet_receiver_set_csi_config(CSI_CONFIG_DISABLE);
		free(p_csifw_ctx->get_data_buffptr);
		p_csifw_ctx->get_data_buffptr = NULL;
		pthread_attr_destroy(&recv_th_attr);
		CSIFW_LOGX;
		return CSIFW_ERROR;
	}
	if (pthread_setname_np(p_csifw_ctx->csi_data_receiver_th, RCVR_TH_NAME) != 0) {
		CSIFW_LOGE("Failed to set receiver thread name - errno: %d (%s)", get_errno(), strerror(get_errno()));
	}
	if (pthread_attr_destroy(&recv_th_attr) != 0) {
		CSIFW_LOGE("Failed to destroy thread attr - errno: %d (%s)", get_errno(), strerror(get_errno()));
	}
	CSIFW_LOGD("CSI Data_Receive_Thread created (thread ID: %lu)", (unsigned long)p_csifw_ctx->csi_data_receiver_th);
	CSIFW_LOGX;
	return res;
}

CSIFW_RES csi_packet_receiver_initialize(void)
{
	CSIFW_LOGV;
	csifw_context_t *p_csifw_ctx = get_csifw_context();
	if (!p_csifw_ctx) {
		CSIFW_LOGE("Invalid context pointer (NULL)");
		CSIFW_LOGX;
		return CSIFW_ERROR_NOT_INITIALIZED;
	}
	int fd;
	mqd_t mq_handle = (mqd_t) ERROR;
	struct mq_attr attr_mq;
	attr_mq.mq_flags = 0;
	attr_mq.mq_maxmsg = CSI_MQ_MSG_COUNT;
	attr_mq.mq_msgsize = sizeof(struct wifi_csi_msg_s);
	CSIFW_LOGD("MQ_NAME: %s, MSG_SIZE: %zu, MQ_TYPE: BLOCKING", CSI_MQ_NAME, attr_mq.mq_msgsize);
	CSIFW_LOGD("Opening message queue: name=%s, maxmsg=%ld, msgsize=%ld",CSI_MQ_NAME, attr_mq.mq_maxmsg, attr_mq.mq_msgsize);
	mq_handle = mq_open(CSI_MQ_NAME, O_RDWR | O_CREAT, 0666, &attr_mq);
	if (mq_handle == (mqd_t) ERROR) {
		CSIFW_LOGE("Failed to open message queue %s. errno: %d (%s)", CSI_MQ_NAME, get_errno(), strerror(get_errno()));
		CSIFW_LOGX;
		return CSIFW_ERROR;
	}
	CSIFW_LOGD("Message queue opened successfully (mq_handle=%p)", mq_handle);
	CSIFW_RES res = open_driver(&fd);
	if (res != CSIFW_OK) {
		mq_close(mq_handle);
		mq_handle = (mqd_t) ERROR;
		CSIFW_LOGX;
		return res;
	}
	CSIFW_LOGD("Starting CSI data collection via IOCTL (fd=%d)", fd);
	int ret = ioctl(fd, CSIIOC_START_CSI, NULL);
	if (ret < OK) {
		CSIFW_LOGE("IOCTL : CSIIOC_START_CSI Failed errno: %d (%s)", get_errno(), strerror(get_errno()));
		mq_close(mq_handle);
		mq_handle = (mqd_t) ERROR;
		close_driver(fd);
		CSIFW_LOGX;
		return CSIFW_ERROR;
	}
	CSIFW_LOGD("Driver data collection started successfully (fd=%d)", fd);
	p_csifw_ctx->data_receiver_fd = fd;
	p_csifw_ctx->mq_handle = mq_handle;
    CSIFW_LOGX;
    return CSIFW_OK;
}

CSIFW_RES csi_packet_receiver_cleanup(void)
{
	CSIFW_LOGV;
	csifw_context_t *p_csifw_ctx = get_csifw_context();
	if (!p_csifw_ctx) {
		CSIFW_LOGE("Invalid context pointer (NULL)");
		CSIFW_LOGX;
		return CSIFW_ERROR_NOT_INITIALIZED;
	}

	CSIFW_RES res;
	int fd = p_csifw_ctx->data_receiver_fd;
	int ret = ioctl(fd, CSIIOC_STOP_CSI, NULL);
	if (ret < OK) {
		CSIFW_LOGE("IOCTL : CSIIOC_STOP_CSI Failed errno: %d (%s)", get_errno(), strerror(get_errno()));
		res = CSIFW_ERROR;
	} else {
		CSIFW_LOGD("Driver data collect stopped");
		res = CSIFW_OK;
	}

	if (p_csifw_ctx->mq_handle != (mqd_t)ERROR) {
		struct mq_attr attr;
		if (mq_getattr(p_csifw_ctx->mq_handle, &attr) != OK) {
			CSIFW_LOGE("mq_getattr failed - errno: %d (%s)", get_errno(), strerror(get_errno()));
		} else {
			CSIFW_LOGD("Draining %d messages from MQ", attr.mq_curmsgs);
			attr.mq_flags |= O_NONBLOCK;
			if (mq_setattr(p_csifw_ctx->mq_handle, &attr, NULL) != OK) {
				CSIFW_LOGE("mq_setattr failed - errno: %d (%s)", get_errno(), strerror(get_errno()));
			} else {
				struct wifi_csi_msg_s msg;
				int prio;
				while (attr.mq_curmsgs > 0) {
					ssize_t size = mq_receive(p_csifw_ctx->mq_handle, (char *)&msg, sizeof(msg), &prio);
					if (size < 0) {
						if (get_errno() == EAGAIN) {
							CSIFW_LOGD("MQ drain complete (queue empty)");
						} else {
							CSIFW_LOGE("mq_receive failed during drain - errno: %d (%s)", get_errno(), strerror(get_errno()));
						}
						break;
					}
					attr.mq_curmsgs--;
				}
			}
		}
		mq_close(p_csifw_ctx->mq_handle);
		p_csifw_ctx->mq_handle = (mqd_t)ERROR;
		CSIFW_LOGD("Data Receiver MQ closed (fd: %d, mq_handle: %p)", p_csifw_ctx->data_receiver_fd, p_csifw_ctx->mq_handle);
	} else {
		CSIFW_LOGD("MQ handle already invalid, skipping drain and close");
	}

	close_driver(fd);
	CSIFW_LOGX;
	return res;
}

CSIFW_RES csi_packet_receiver_stop_collect(void)
{
	CSIFW_LOGV;
	CSIFW_RES res = CSIFW_OK;
	csifw_context_t *p_csifw_ctx = get_csifw_context();
	if (!p_csifw_ctx) {
		CSIFW_LOGE("Invalid context pointer (NULL)");
		CSIFW_LOGX;
		return CSIFW_ERROR_NOT_INITIALIZED;
	}
	p_csifw_ctx->data_receiver_thread_stop = true;
	if (p_csifw_ctx->mq_handle != (mqd_t) ERROR) {
		CSIFW_LOGD("Sending dummy message to close blocking mq");
		struct wifi_csi_msg_s msg;
		msg.msgId = CSI_MSG_ERROR;
		struct timespec timeout;
		clock_gettime(CLOCK_REALTIME, &timeout);
		timeout.tv_sec += 1;
		int mq_send_ret = mq_timedsend(p_csifw_ctx->mq_handle, (FAR const char *)&msg, sizeof(msg), MQ_PRIO_MAX, &timeout);
		if (mq_send_ret != 0) {
    		if (errno == ETIMEDOUT) {
        		CSIFW_LOGE("Timeout sending dummy message - message queue may be full");
    		} else {
        		CSIFW_LOGE("Failed to send dummy message - errno: %d (%s)", errno, strerror(errno));
    		}
		} 
	} else {
		CSIFW_LOGE("Failed to close blocking mq as MQ_Discriptor is Invalid");
	}
	if (pthread_join(p_csifw_ctx->csi_data_receiver_th, NULL) != 0) {
		CSIFW_LOGD("Pthread join fail, errno=%d (%s)", errno, strerror(errno));
	}
	CSIFW_LOGD("Receiver thread join done");
	if (p_csifw_ctx->get_data_buffptr) {
		free(p_csifw_ctx->get_data_buffptr);
		p_csifw_ctx->get_data_buffptr = NULL;
	}
	if (p_csifw_ctx->disable_required) {
		p_csifw_ctx->disable_required = false;
		res = csi_packet_receiver_set_csi_config(CSI_CONFIG_DISABLE);
		if (res != CSIFW_OK) {
			CSIFW_LOGX;
			return res;
		}
		CSIFW_LOGD("CSI Data Collection Stopped");
		CSIFW_LOGX;
		return res;
	}
	CSIFW_LOGI("Disable not required as wifi disconnected");
	CSIFW_LOGI("CSI Data Collection Stopped");
	CSIFW_LOGX;
	return CSIFW_OK;
}

CSIFW_RES csi_packet_receiver_deinit(void)
{
	CSIFW_LOGV;
	csifw_context_t *p_csifw_ctx = get_csifw_context();
	if (!p_csifw_ctx) {
		CSIFW_LOGE("Invalid context pointer (NULL)");
		CSIFW_LOGX;
		return CSIFW_ERROR_NOT_INITIALIZED;
	}
	p_csifw_ctx->CSI_DataCallback = NULL;
	CSIFW_LOGD("CSI packet receiver successfully deinitialized (callback: %p)",
		p_csifw_ctx->CSI_DataCallback);
	CSIFW_LOGX;
	return CSIFW_OK;
}


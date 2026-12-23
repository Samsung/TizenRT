/****************************************************************************
 *
 * Copyright 2024 Samsung Electronics All Rights Reserved.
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

/****************************************************************************
 * Included Files
 ****************************************************************************/
#include <tinyara/config.h>
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <errno.h>
#include <limits.h>
#include <unistd.h>
#include <pthread.h>
#ifndef CONFIG_DISABLE_POLL
#include <poll.h>
#endif
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <tinyara/serial/tioctl.h>
/****************************************************************************
 * Pre-processor Definitions
 ****************************************************************************/
#ifndef CONFIG_EXAMPLES_UART_LOOPBACK_PORT
#define CONFIG_EXAMPLES_UART_LOOPBACK_PORT 2
#endif

#define UART_DEV_PATH           "/dev/ttyS%d"
#define UART_DEV_PATH_MAX_LEN   12

#define UART_POLL_TIMEOUT_MS	10000

#define TEST_STR		"1234567890abcdefghijklmnopqrstuvwxyz"
#define TEST_STR_LEN	37

/* perf mode: framed, sequence-numbered stream for loss measurement */

#define PERF_MAGIC0             0xa5
#define PERF_MAGIC1             0x5a
#define PERF_HDR_LEN            8	/* magic(2) + seq(4) + payload length(2) */
#define PERF_TAIL_LEN           2	/* fletcher-16 over seq, length and payload */
#define PERF_MAX_PAYLOAD        1024
#define PERF_MAX_FRAME          (PERF_HDR_LEN + PERF_MAX_PAYLOAD + PERF_TAIL_LEN)
#define PERF_RX_CHUNK           1024
#define PERF_RX_BUF_SIZE        (PERF_MAX_FRAME + PERF_RX_CHUNK)
#define PERF_DEFAULT_BAUD       115200
#define PERF_DEFAULT_PAYLOAD    256
#define PERF_DEFAULT_COUNT      1000
#define PERF_POLL_MS            100
#define PERF_IDLE_TIMEOUT_MS    2000
#define PERF_RX_PRIORITY        120
#define PERF_TX_PRIORITY        110
#define PERF_THREAD_STACKSIZE   4096
#define PERF_MAX_DETAIL         4
#define PERF_DETAIL_BYTES       16

/* Reason printed when clock_gettime(CLOCK_MONOTONIC) fails */

#ifdef CONFIG_CLOCK_MONOTONIC
#define PERF_CLOCK_HINT         ""
#else
#define PERF_CLOCK_HINT         " - CONFIG_CLOCK_MONOTONIC is not enabled"
#endif

/* suite mode: three tests at each baud rate, then one run back at a low rate */

#define SUITE_SHORT_SEC         5
#define SUITE_LARGE_SEC         10
#define SUITE_SOAK_SEC          120
#define SUITE_RETURN_SEC        10
#define SUITE_RETURN_BAUD       115200
#define SUITE_SOAK_PAYLOAD      256
#define SUITE_MIN_FRAMES        20
#define SUITE_TESTS             3
#define SUITE_NBAUDS            ((int)(sizeof(g_suite_bauds) / sizeof(g_suite_bauds[0])))
#define SUITE_NRUNS             (SUITE_NBAUDS * SUITE_TESTS + 1)
#define SUITE_LINE_WIDTH        70	/* summary width */
#define SUITE_FAILED_INDENT     18	/* strlen("Failed baud rates:") */

/* Command line options; each command accepts a subset of them */

#define OPT_PORT                (1 << 0)
#define OPT_BAUD                (1 << 1)
#define OPT_INTERNAL            (1 << 2)
#define OPT_SIZE                (1 << 3)
#define OPT_COUNT               (1 << 4)
#define OPT_PORT_MAX            99

#ifndef CONFIG_DISABLE_POLL
#define HELP_PERF               " perf"
#define HELP_PERF_SUITE         " perf suite"
#else
#define HELP_PERF               ""
#define HELP_PERF_SUITE         ""
#endif

/****************************************************************************
 * Private Types
 ****************************************************************************/

struct loopback_args_s {
	int port;
	int baud;				/* 0: keep (start) or PERF_DEFAULT_BAUD (perf) */
	int payload;
	uint32_t count;
	bool internal;
};

struct loopback_opt_s {
	const char *short_name;
	const char *long_name;
	int flag;
};

static const struct loopback_opt_s g_loopback_opts[] = {
	{"-p", "--port", OPT_PORT},
	{"-b", "--baud", OPT_BAUD},
	{"-l", "--internal", OPT_INTERNAL},
	{"-s", "--size", OPT_SIZE},
	{"-n", "--count", OPT_COUNT},
};

static struct loopback_args_s g_start_args;

#ifndef CONFIG_DISABLE_POLL
/* First corrupted frames, reported after the result line */

struct perf_detail_s {
	uint32_t next_seq;
	uint32_t seq;
	int offset;
	int start;
	int len;				/* bytes valid in data; less than PERF_DETAIL_BYTES for short frames */
	uint8_t data[PERF_DETAIL_BYTES];
};

struct perf_ctx_s {
	int fd;
	int payload;
	uint32_t count;
	volatile bool stop;
	volatile bool tx_done;
	bool stall;
	int tx_err;
	int rx_err;
	uint32_t tx_pkts;
	uint32_t tx_bytes;
	uint32_t rx_bytes;
	uint32_t rx_ok;
	uint32_t corrupt;
	uint32_t junk;
	uint32_t next_seq;
	int ndetail;
	struct perf_detail_s detail[PERF_MAX_DETAIL];
	struct timespec start;
	struct timespec end;
	uint32_t elapsed_ms;
	uint32_t kbps;
	bool pass;
};

enum suite_result_e {
	SUITE_SKIP,
	SUITE_PASS,
	SUITE_FAIL,
};

struct suite_test_s {
	const char *name;
	int payload;
	int sec;
};

struct suite_run_s {
	const struct suite_test_s *test;
	int baud;
	uint32_t count;
	uint32_t lost;
	uint32_t corrupt;
	uint32_t junk;
	uint32_t rx_bytes;
	uint32_t elapsed_ms;
	enum suite_result_e result;
};

static struct perf_ctx_s g_perf;
static uint8_t g_perf_txbuf[PERF_MAX_FRAME];
static uint8_t g_perf_rxbuf[PERF_RX_BUF_SIZE];
static volatile bool g_perf_running;

/* Every standard rate of termios.h from B9600 up, then one rate above them */

static const int g_suite_bauds[] = {
	B9600, B19200, B38400, B57600, B115200, B128000, B230400, B256000,
	B460800, B500000, B576000, B921600, B1000000, B1152000, B1500000,
	B2000000, B2500000, B3000000, 8000000
};

/* A baud rate passes only if all of these pass. The soak runs last and is
 * skipped when a shorter test at the same baud rate has already failed.
 */

static const struct suite_test_s g_suite_tests[SUITE_TESTS] = {
	{"1B frames", 1, SUITE_SHORT_SEC},
	{"1024B frames", PERF_MAX_PAYLOAD, SUITE_LARGE_SEC},
	{"256B soak", SUITE_SOAK_PAYLOAD, SUITE_SOAK_SEC},
};

static const struct suite_test_s g_suite_return = {"256B frames", SUITE_SOAK_PAYLOAD, SUITE_RETURN_SEC};

static struct suite_run_s g_suite_runs[SUITE_NRUNS];
#endif

static bool is_running;

static int uart_tx_loop(pthread_addr_t *arg)
{
	int fd = 0;
	int tx_test_count = 0;
	char port[UART_DEV_PATH_MAX_LEN] = {'\0'};
	int port_num = (int)arg;

	snprintf(port, UART_DEV_PATH_MAX_LEN, UART_DEV_PATH, port_num);

	printf("UART TX THREAD START [Port: %s]\n", port);

	fd = open(port, O_RDWR | O_SYNC, 0666);
	if (fd < 0) {
		printf("ERROR: Failed to open %s Tx UART(%d):\n", port, get_errno());
		return -1;
	}

	while (is_running) {
		tx_test_count++;
		usleep(200*1000);

		char test_data[TEST_STR_LEN] = TEST_STR;
		write(fd, (void *)test_data, TEST_STR_LEN);
		printf("SEND UART(%d): %s\n", tx_test_count, TEST_STR, TEST_STR_LEN);
	}

	close(fd);
	return 0;
}

static int uart_rx_loop(pthread_addr_t *arg)
{
	int fd = 0;
	char port[UART_DEV_PATH_MAX_LEN] = {'\0'};
	ssize_t ret_size;
	int remain_size;
	char *read_ptr;
	int rx_test_count = 0;
	char read_buf[TEST_STR_LEN];
	int port_num = (int)arg;

	snprintf(port, UART_DEV_PATH_MAX_LEN, UART_DEV_PATH, port_num);

	printf("UART RX THREAD START [Port: %s]\n", port);

	fd = open(port, O_RDWR | O_SYNC, 0666);
	if (fd < 0) {
		printf("ERROR: Failed to open %s Rx UART(%d):\n", port, get_errno());
		return -1;
	}

	while (is_running) {
		rx_test_count++;
		read_ptr = (char *)&read_buf;
		remain_size = TEST_STR_LEN;

		while (0 < remain_size) {

#ifndef CONFIG_DISABLE_POLL
			struct pollfd fds[1];
			fds[0].fd = fd;
			fds[0].events = POLLIN;
			if (poll(fds, 1, UART_POLL_TIMEOUT_MS) < 0) {
				printf("Fail to poll(%d):\n", get_errno());
				close(fd);
				return -1;
			}
			if (!(fds[0].revents & POLLIN)) {
				printf("RESULT(%d): FAILED (Timeout)\n", rx_test_count);
				continue;
			}
#endif
			ret_size = read(fd, (void *)read_ptr, remain_size);
			remain_size -= ret_size;
			read_ptr += ret_size;
		}
		printf("RECEIVE(%d): %s\n", rx_test_count, read_buf);
		if (strncmp(read_buf, TEST_STR, TEST_STR_LEN) == 0) {
			printf("RESULT(%d): PASSED\n", rx_test_count);
		} else {
			printf("RESULT(%d): FAILED (It does not match)\n", rx_test_count);
		}
	}

	close(fd);
	return 0;
}

/* Save the termios of fd, then set raw 8N1 if raw and the baud rate if baud > 0 */

static int __config_port(int fd, int baud, bool raw, struct termios *saved)
{
	struct termios tio;

	if (tcgetattr(fd, &tio) < 0) {
		return -errno;
	}
	*saved = tio;

	if (raw) {
		tio.c_iflag &= ~(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON | IXOFF);
		tio.c_oflag &= ~OPOST;
		tio.c_lflag &= ~(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
		tio.c_cflag &= ~(CSIZE | PARENB | CSTOPB | CRTSCTS);
		tio.c_cflag |= CS8 | CLOCAL | CREAD;
	}
	if (baud > 0) {
		cfsetispeed(&tio, baud);
		cfsetospeed(&tio, baud);
	}
	if (tcsetattr(fd, TCSANOW, &tio) < 0) {
		return -errno;
	}

	(void)tcflush(fd, TCIOFLUSH);

	return OK;
}

static int __set_loopback(int fd, bool enable)
{
	bool loopback = enable;

	if (ioctl(fd, TIOCLOOPBACK, (unsigned long)&loopback) < 0) {
		return -errno;
	}

	return OK;
}

/* Accept only a plain decimal number: no sign, no trailing characters */

static int __parse_number(const char *str, unsigned long *value)
{
	char *end;

	if (str == NULL || *str < '0' || *str > '9') {
		return -1;
	}

	*value = strtoul(str, &end, 10);
	if (*end != '\0') {
		return -1;
	}

	return OK;
}

static void __init_args(struct loopback_args_s *args)
{
	args->port = CONFIG_EXAMPLES_UART_LOOPBACK_PORT;
	args->baud = 0;
	args->payload = PERF_DEFAULT_PAYLOAD;
	args->count = PERF_DEFAULT_COUNT;
	args->internal = false;
}

/* Parse argv[2..] into args. allowed is the set of OPT_* the command accepts. */

static int __parse_args(int argc, char **argv, int allowed, struct loopback_args_s *args)
{
	const struct loopback_opt_s *opt;
	unsigned long value;
	bool valid;
	int i;
	int j;

	for (i = 2; i < argc; i++) {
		opt = NULL;
		for (j = 0; j < (int)(sizeof(g_loopback_opts) / sizeof(g_loopback_opts[0])); j++) {
			if (strcmp(argv[i], g_loopback_opts[j].short_name) == 0 || strcmp(argv[i], g_loopback_opts[j].long_name) == 0) {
				opt = &g_loopback_opts[j];
				break;
			}
		}

		if (opt == NULL || (opt->flag & allowed) == 0) {
			printf("ERROR: \"%s %s\" is not a valid option\n\n", argv[1], argv[i]);
			return -1;
		}

		if (opt->flag == OPT_INTERNAL) {
			args->internal = true;
			continue;
		}

		if (i + 1 >= argc || __parse_number(argv[i + 1], &value) < 0) {
			printf("ERROR: %s needs a decimal number\n\n", argv[i]);
			return -1;
		}
		i++;

		switch (opt->flag) {
		case OPT_PORT:
			valid = (value <= OPT_PORT_MAX);
			args->port = (int)value;
			break;
		case OPT_BAUD:
			valid = (value > 0 && value <= INT_MAX);
			args->baud = (int)value;
			break;
		case OPT_SIZE:
			valid = (value > 0 && value <= PERF_MAX_PAYLOAD);
			args->payload = (int)value;
			break;
		default:
			valid = (value > 0);
			args->count = (uint32_t)value;
			break;
		}

		if (!valid) {
			printf("ERROR: %s %s is out of range\n\n", argv[i - 1], argv[i]);
			return -1;
		}
	}

	return OK;
}

#ifndef CONFIG_DISABLE_POLL
static uint16_t __perf_fletcher16(const uint8_t *data, int len)
{
	uint32_t sum1 = 0xff;
	uint32_t sum2 = 0xff;
	int blk;

	while (len > 0) {
		blk = (len > 256) ? 256 : len;
		len -= blk;
		do {
			sum1 += *data++;
			sum2 += sum1;
		} while (--blk);
		sum1 = (sum1 & 0xff) + (sum1 >> 8);
		sum2 = (sum2 & 0xff) + (sum2 >> 8);
	}

	return (uint16_t)(((sum2 & 0xff) << 8) | (sum1 & 0xff));
}

static inline uint8_t __perf_pattern(uint32_t seq, int idx)
{
	return (uint8_t)(seq * 31 + idx * 7 + (idx >> 8));
}

static int __perf_build_frame(uint8_t *buf, uint32_t seq, int payload)
{
	uint16_t sum;
	int i;

	buf[0] = PERF_MAGIC0;
	buf[1] = PERF_MAGIC1;
	buf[2] = (uint8_t)seq;
	buf[3] = (uint8_t)(seq >> 8);
	buf[4] = (uint8_t)(seq >> 16);
	buf[5] = (uint8_t)(seq >> 24);
	buf[6] = (uint8_t)payload;
	buf[7] = (uint8_t)(payload >> 8);
	for (i = 0; i < payload; i++) {
		buf[PERF_HDR_LEN + i] = __perf_pattern(seq, i);
	}

	sum = __perf_fletcher16(&buf[2], PERF_HDR_LEN - 2 + payload);
	buf[PERF_HDR_LEN + payload] = (uint8_t)sum;
	buf[PERF_HDR_LEN + payload + 1] = (uint8_t)(sum >> 8);

	return PERF_HDR_LEN + payload + PERF_TAIL_LEN;
}

static bool __perf_check_frame(const uint8_t *frame, int payload, uint32_t *seq)
{
	uint16_t sum;
	int i;

	*seq = (uint32_t)frame[2] | ((uint32_t)frame[3] << 8) | ((uint32_t)frame[4] << 16) | ((uint32_t)frame[5] << 24);
	sum = (uint16_t)(frame[PERF_HDR_LEN + payload] | (frame[PERF_HDR_LEN + payload + 1] << 8));
	if (__perf_fletcher16(&frame[2], PERF_HDR_LEN - 2 + payload) != sum) {
		return false;
	}

	for (i = 0; i < payload; i++) {
		if (frame[PERF_HDR_LEN + i] != __perf_pattern(*seq, i)) {
			return false;
		}
	}

	return true;
}

static void __perf_record_detail(struct perf_ctx_s *ctx, const uint8_t *frame, uint32_t seq)
{
	struct perf_detail_s *detail;
	int flen = PERF_HDR_LEN + ctx->payload + PERF_TAIL_LEN;
	int len;
	int offset;
	int start;

	if (ctx->ndetail >= PERF_MAX_DETAIL) {
		return;
	}

	/* Locate the first payload byte that differs from the pattern of the frame's own sequence */

	for (offset = 0; offset < ctx->payload; offset++) {
		if (frame[PERF_HDR_LEN + offset] != __perf_pattern(seq, offset)) {
			break;
		}
	}

	/*
	 * Center the dump window on that byte but keep it inside the frame.
	 * A frame shorter than the window (payload < 6) is dumped whole.
	 */

	len = (flen < PERF_DETAIL_BYTES) ? flen : PERF_DETAIL_BYTES;
	start = PERF_HDR_LEN + offset - (PERF_DETAIL_BYTES / 2);
	if (start > flen - len) {
		start = flen - len;
	}
	if (start < 0) {
		start = 0;
	}

	detail = &ctx->detail[ctx->ndetail++];
	detail->next_seq = ctx->next_seq;
	detail->seq = seq;
	detail->offset = offset;
	detail->start = start;
	detail->len = len;
	memcpy(detail->data, &frame[start], len);
}

/* Consume every complete frame in buf and return the number of bytes left */

static int __perf_parse(struct perf_ctx_s *ctx, uint8_t *buf, int len)
{
	int flen = PERF_HDR_LEN + ctx->payload + PERF_TAIL_LEN;
	int pos = 0;
	uint8_t *frame;
	uint32_t seq;

	while (len - pos >= PERF_HDR_LEN) {
		frame = &buf[pos];
		if (frame[0] != PERF_MAGIC0 || frame[1] != PERF_MAGIC1 || (frame[6] | (frame[7] << 8)) != ctx->payload) {
			/* Not at a frame boundary: drop one byte and resync */
			ctx->junk++;
			pos++;
			continue;
		}

		if (len - pos < flen) {
			break;
		}

		if (!__perf_check_frame(frame, ctx->payload, &seq) || seq < ctx->next_seq) {
			__perf_record_detail(ctx, frame, seq);
			ctx->corrupt++;
			pos++;
			continue;
		}

		ctx->rx_ok++;
		ctx->next_seq = seq + 1;
		pos += flen;
	}

	if (pos > 0) {
		memmove(buf, &buf[pos], len - pos);
	}

	return len - pos;
}

/* Read the start time and report why when CLOCK_MONOTONIC cannot be read */

static void __perf_get_start_time(const char *tag, struct timespec *ts)
{
	if (clock_gettime(CLOCK_MONOTONIC, ts) < 0) {
		printf("%s WARN: clock_gettime(CLOCK_MONOTONIC) failed (errno %d)%s, elapsed time is not measured\n", tag, get_errno(), PERF_CLOCK_HINT);
	}
}

static uint32_t __perf_elapsed_ms(const struct timespec *from, const struct timespec *to)
{
	int64_t ms;

	ms = (int64_t)(to->tv_sec - from->tv_sec) * 1000 + (to->tv_nsec - from->tv_nsec) / 1000000;

	return (ms > 0) ? (uint32_t)ms : 0;
}

static void *__perf_tx_thread(void *arg)
{
	struct perf_ctx_s *ctx = (struct perf_ctx_s *)arg;
	struct pollfd pfd;
	uint32_t seq;
	ssize_t nwritten;
	int len;
	int off;

	for (seq = 0; seq < ctx->count && !ctx->stop; seq++) {
		len = __perf_build_frame(g_perf_txbuf, seq, ctx->payload);
		off = 0;
		while (off < len && !ctx->stop) {
			nwritten = write(ctx->fd, &g_perf_txbuf[off], len - off);
			if (nwritten > 0) {
				off += nwritten;
				ctx->tx_bytes += nwritten;
				continue;
			}

			if (nwritten < 0 && errno != EAGAIN && errno != EINTR) {
				ctx->tx_err = errno;
				ctx->stop = true;
				break;
			}

			/* TX buffer is full: wait until the driver drains it */

			pfd.fd = ctx->fd;
			pfd.events = POLLOUT;
			pfd.revents = 0;
			(void)poll(&pfd, 1, PERF_POLL_MS);
		}

		if (off == len) {
			ctx->tx_pkts++;
		}
	}

	ctx->tx_done = true;

	return NULL;
}

static void *__perf_rx_thread(void *arg)
{
	struct perf_ctx_s *ctx = (struct perf_ctx_s *)arg;
	struct pollfd pfd;
	ssize_t nread;
	int buffered = 0;
	int idle_ms = 0;
	int ret;

	while (!ctx->stop && ctx->next_seq < ctx->count) {
		pfd.fd = ctx->fd;
		pfd.events = POLLIN;
		pfd.revents = 0;
		ret = poll(&pfd, 1, PERF_POLL_MS);
		if (ret < 0) {
			if (errno == EINTR) {
				continue;
			}
			ctx->rx_err = errno;
			break;
		}

		if (ret == 0 || (pfd.revents & POLLIN) == 0) {
			idle_ms += PERF_POLL_MS;
			if (idle_ms >= PERF_IDLE_TIMEOUT_MS) {
				/* Nothing arrived for a while: either the tail was lost or RX stalled */
				if (!ctx->tx_done) {
					ctx->stall = true;
				}
				break;
			}
			continue;
		}

		nread = read(ctx->fd, &g_perf_rxbuf[buffered], PERF_RX_BUF_SIZE - buffered);
		if (nread < 0) {
			if (errno == EAGAIN || errno == EINTR) {
				continue;
			}
			ctx->rx_err = errno;
			break;
		}

		if (nread == 0) {
			continue;
		}

		idle_ms = 0;
		ctx->rx_bytes += nread;
		buffered = __perf_parse(ctx, g_perf_rxbuf, buffered + nread);
		clock_gettime(CLOCK_MONOTONIC, &ctx->end);
	}

	ctx->stop = true;

	return NULL;
}

static int __perf_create_thread(pthread_t *tid, int priority, void *(*entry)(void *), const char *name)
{
	pthread_attr_t attr;
	struct sched_param param;
	int ret;

	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, PERF_THREAD_STACKSIZE);
	param.sched_priority = priority;
	pthread_attr_setschedparam(&attr, &param);
	ret = pthread_create(tid, &attr, entry, &g_perf);
	pthread_attr_destroy(&attr);
	if (ret != 0) {
		return -ret;
	}
	(void)pthread_setname_np(*tid, name);

	return OK;
}

static int __perf_run(int port_num, int baud, int payload, uint32_t count, bool internal_loopback)
{
	struct perf_ctx_s *ctx = &g_perf;
	char port[UART_DEV_PATH_MAX_LEN] = {'\0'};
	struct termios saved;
	pthread_t rx_tid;
	pthread_t tx_tid;
	uint32_t lost;
	int ret;
	int i;

	memset(ctx, 0, sizeof(*ctx));
	ctx->payload = payload;
	ctx->count = count;

	snprintf(port, UART_DEV_PATH_MAX_LEN, UART_DEV_PATH, port_num);
	ctx->fd = open(port, O_RDWR | O_NOCTTY | O_NONBLOCK);
	if (ctx->fd < 0) {
		printf("PERF ERROR: open %s failed (%d)\n", port, get_errno());
		return -1;
	}

	ret = __config_port(ctx->fd, baud, true, &saved);
	if (ret < 0) {
		printf("PERF ERROR: configure %s at %d failed (%d)\n", port, baud, ret);
		close(ctx->fd);
		return -1;
	}

	if (internal_loopback) {
		ret = __set_loopback(ctx->fd, true);
		if (ret < 0) {
			printf("PERF ERROR: TIOCLOOPBACK failed (%d)\n", ret);
			internal_loopback = false;
		}
	}

	printf("PERF START port=%s baud=%d payload=%d count=%u loopback=%s\n", port, baud, payload, count, internal_loopback ? "internal" : "external");

	__perf_get_start_time("PERF", &ctx->start);
	ctx->end = ctx->start;

	ret = __perf_create_thread(&rx_tid, PERF_RX_PRIORITY, __perf_rx_thread, "uart_perf_rx");
	if (ret < 0) {
		printf("PERF ERROR: rx thread create failed (%d)\n", ret);
		goto errout;
	}

	ret = __perf_create_thread(&tx_tid, PERF_TX_PRIORITY, __perf_tx_thread, "uart_perf_tx");
	if (ret < 0) {
		printf("PERF ERROR: tx thread create failed (%d)\n", ret);
		ctx->stop = true;
		pthread_join(rx_tid, NULL);
		goto errout;
	}

	pthread_join(tx_tid, NULL);
	pthread_join(rx_tid, NULL);

	ctx->elapsed_ms = __perf_elapsed_ms(&ctx->start, &ctx->end);
	ctx->kbps = (ctx->elapsed_ms > 0) ? (uint32_t)(((uint64_t)ctx->rx_bytes * 8) / ctx->elapsed_ms) : 0;
	ctx->pass = (ctx->rx_ok == count) && (ctx->corrupt == 0) && (ctx->junk == 0) && !ctx->stall && (ctx->rx_bytes == ctx->tx_bytes) && (ctx->tx_err == 0) && (ctx->rx_err == 0);
	lost = count - ctx->rx_ok;

	printf("PERF RESULT baud=%d payload=%d tx_pkts=%u rx_ok=%u lost=%u corrupt=%u junk=%u tx_bytes=%u rx_bytes=%u stall=%d tx_err=%d rx_err=%d elapsed_ms=%u kbps=%u %s\n",
		   baud, payload, ctx->tx_pkts, ctx->rx_ok, lost, ctx->corrupt, ctx->junk, ctx->tx_bytes, ctx->rx_bytes, ctx->stall, ctx->tx_err, ctx->rx_err, ctx->elapsed_ms, ctx->kbps, ctx->pass ? "PASS" : "FAIL");
	for (i = 0; i < ctx->ndetail; i++) {
		struct perf_detail_s *detail = &ctx->detail[i];
		int start = detail->start;
		int j;

		printf("PERF CORRUPT seq=%u next_seq=%u first_bad_payload_off=%d dump@%d:", detail->seq, detail->next_seq, detail->offset, start);
		for (j = 0; j < detail->len; j++) {
			printf(" %02x", detail->data[j]);
		}
		printf(" | expect:");
		for (j = 0; j < detail->len; j++) {
			int idx = start + j - PERF_HDR_LEN;
			if (idx >= 0 && idx < ctx->payload) {
				printf(" %02x", __perf_pattern(detail->seq, idx));
			} else {
				printf(" --");
			}
		}
		printf("\n");
	}
	ret = ctx->pass ? OK : -1;

errout:
	if (internal_loopback) {
		(void)__set_loopback(ctx->fd, false);
	}
	(void)tcsetattr(ctx->fd, TCSANOW, &saved);
	close(ctx->fd);

	return ret;
}

static int __perf_main(struct loopback_args_s *args)
{
	int baud = (args->baud > 0) ? args->baud : PERF_DEFAULT_BAUD;
	int ret;

	if (is_running || g_perf_running) {
		printf("PERF ERROR: another uart_loopback test is running\n");
		return -1;
	}

	g_perf_running = true;
	ret = __perf_run(args->port, baud, args->payload, args->count, args->internal);
	g_perf_running = false;

	return ret;
}

static uint32_t __suite_frames(int baud, int payload, int sec)
{
	uint64_t frames;

	/* 8N1 carries one byte in 10 bits */

	frames = (uint64_t)baud / 10 * sec / (PERF_HDR_LEN + payload + PERF_TAIL_LEN);

	return (frames < SUITE_MIN_FRAMES) ? SUITE_MIN_FRAMES : (uint32_t)frames;
}

static void __suite_run(int index, const struct suite_test_s *test, int baud, struct loopback_args_s *args)
{
	struct suite_run_s *run = &g_suite_runs[index];
	struct perf_ctx_s *ctx = &g_perf;

	run->test = test;
	run->baud = baud;
	run->count = __suite_frames(baud, test->payload, test->sec);

	printf("\nSUITE RUN %d/%d: %d bps, %s x %u (about %d s)\n", index + 1, SUITE_NRUNS, baud, test->name, run->count, test->sec);
	run->result = (__perf_run(args->port, baud, test->payload, run->count, args->internal) == OK) ? SUITE_PASS : SUITE_FAIL;
	run->lost = run->count - ctx->rx_ok;
	run->corrupt = ctx->corrupt;
	run->junk = ctx->junk;
	run->rx_bytes = ctx->rx_bytes;
	run->elapsed_ms = ctx->elapsed_ms;
}

static bool __suite_baud_pass(int baud_index)
{
	int t;

	for (t = 0; t < SUITE_TESTS; t++) {
		if (g_suite_runs[baud_index * SUITE_TESTS + t].result != SUITE_PASS) {
			return false;
		}
	}

	return true;
}

static const char *__suite_result_str(enum suite_result_e result)
{
	switch (result) {
	case SUITE_PASS:
		return "PASS";
	case SUITE_FAIL:
		return "FAIL";
	default:
		return "skip";
	}
}

static int __suite_print_summary(struct loopback_args_s *args, uint32_t total_sec)
{
	const char *mode = args->internal ? "internal loopback" : "external TX-RX short";
	struct suite_run_s *last = &g_suite_runs[SUITE_NRUNS - 1];
	struct suite_run_s *run;
	struct suite_run_s *soak;
	char frames[12];
	char kbs[12];
	char num[12];
	uint32_t tenths;
	bool contiguous = true;
	bool pass;
	int max_baud = 0;
	int npass = 0;
	int nrun = 0;
	int nfail = 0;
	int col;
	int len;
	int b;
	int i;

	for (i = 0; i < SUITE_NRUNS; i++) {
		if (g_suite_runs[i].result != SUITE_SKIP) {
			nrun++;
		}
		if (g_suite_runs[i].result == SUITE_FAIL) {
			nfail++;
		}
	}

	printf("\n=========================== SUITE SUMMARY ============================\n");
	printf("Port /dev/ttyS%d, %s, %d runs, %u min %u s\n", args->port, mode, nrun, total_sec / 60, total_sec % 60);
	printf("A baud rate passes only if all three tests pass.\n");
	printf("Soak: %dB frames for %d s. KB/s: received bytes per second.\n\n", SUITE_SOAK_PAYLOAD, SUITE_SOAK_SEC);

	/* One column per entry of g_suite_tests */

	printf("  Baud      1B     1024B  Soak   Soak frames  Soak KB/s  Result\n");
	for (b = 0; b < SUITE_NBAUDS; b++) {
		run = &g_suite_runs[b * SUITE_TESTS];
		soak = &run[SUITE_TESTS - 1];
		pass = __suite_baud_pass(b);
		if (pass) {
			npass++;
			if (contiguous) {
				max_baud = g_suite_bauds[b];
			}
		} else {
			contiguous = false;
		}

		snprintf(frames, sizeof(frames), "-");
		snprintf(kbs, sizeof(kbs), "-");
		if (soak->result != SUITE_SKIP) {
			snprintf(frames, sizeof(frames), "%u", soak->count);
		}
		if (soak->result == SUITE_PASS && soak->elapsed_ms > 0) {
			/* Bytes per millisecond is KB/s with 1 KB = 1000 bytes */

			tenths = (uint32_t)((uint64_t)soak->rx_bytes * 10 / soak->elapsed_ms);
			snprintf(kbs, sizeof(kbs), "%u.%u", tenths / 10, tenths % 10);
		}

		printf("  %-10d%-7s%-7s%-7s%-13s%-11s%s\n", g_suite_bauds[b], __suite_result_str(run[0].result), __suite_result_str(run[1].result), __suite_result_str(soak->result), frames, kbs, pass ? "PASS" : "FAIL");
	}

	printf("\n  Return to %d after %d: %s\n", SUITE_RETURN_BAUD, g_suite_bauds[SUITE_NBAUDS - 1], __suite_result_str(last->result));

	if (nfail > 0) {
		printf("\nFailed runs:\n");
		for (i = 0; i < SUITE_NRUNS; i++) {
			run = &g_suite_runs[i];
			if (run->result == SUITE_FAIL) {
				printf("  %d %s: lost %u/%u, corrupt %u, junk %u\n", run->baud, run->test->name, run->lost, run->count, run->corrupt, run->junk);
			}
		}
	}

	pass = (npass == SUITE_NBAUDS) && (last->result == SUITE_PASS);

	printf("----------------------------------------------------------------------\n");
	printf("RESULT: %s - %d/%d baud rates passed%s\n", pass ? "PASS" : "FAIL", npass, SUITE_NBAUDS, (last->result == SUITE_PASS) ? "" : ", return failed");
	if (npass < SUITE_NBAUDS) {
		/* Wrap the list under its first rate to keep the summary width */

		printf("Failed baud rates:");
		col = SUITE_FAILED_INDENT;
		for (b = 0; b < SUITE_NBAUDS; b++) {
			if (__suite_baud_pass(b)) {
				continue;
			}
			len = snprintf(num, sizeof(num), " %d", g_suite_bauds[b]);
			if (col + len > SUITE_LINE_WIDTH) {
				printf("\n%*s", SUITE_FAILED_INDENT, "");
				col = SUITE_FAILED_INDENT;
			}
			printf("%s", num);
			col += len;
		}
		printf("\n");
	}
	if (max_baud > 0) {
		printf("MAX STABLE BAUD: %d (%s)\n", max_baud, mode);
	} else {
		printf("MAX STABLE BAUD: none (%s)\n", mode);
	}
	printf("======================================================================\n");

	return pass ? OK : -1;
}

static int __suite_main(struct loopback_args_s *args)
{
	struct timespec start = {0, 0};	/* stay 0 when CLOCK_MONOTONIC cannot be read */
	struct timespec end = {0, 0};
	bool short_pass;
	int index;
	int b;
	int t;
	int ret;

	if (is_running || g_perf_running) {
		printf("SUITE ERROR: another uart_loopback test is running\n");
		return -1;
	}

	g_perf_running = true;
	memset(g_suite_runs, 0, sizeof(g_suite_runs));
	__perf_get_start_time("SUITE", &start);

	printf("SUITE START port=/dev/ttyS%d loopback=%s runs=%d, takes %d min or more\n", args->port, args->internal ? "internal" : "external", SUITE_NRUNS,
		   (SUITE_NBAUDS * (SUITE_SHORT_SEC + SUITE_LARGE_SEC + SUITE_SOAK_SEC) + SUITE_RETURN_SEC + 59) / 60);

	for (b = 0; b < SUITE_NBAUDS; b++) {
		short_pass = true;
		for (t = 0; t < SUITE_TESTS; t++) {
			index = b * SUITE_TESTS + t;
			if (t == SUITE_TESTS - 1 && !short_pass) {
				/* The baud rate has already failed: save the soak time */

				g_suite_runs[index].test = &g_suite_tests[t];
				g_suite_runs[index].baud = g_suite_bauds[b];
				printf("\nSUITE SKIP %d/%d: %d bps, %s (a shorter test failed)\n", index + 1, SUITE_NRUNS, g_suite_bauds[b], g_suite_tests[t].name);
				continue;
			}

			__suite_run(index, &g_suite_tests[t], g_suite_bauds[b], args);
			if (g_suite_runs[index].result != SUITE_PASS) {
				short_pass = false;
			}
		}
	}

	/* Reconfigure from the highest rate back to a low rate */

	__suite_run(SUITE_NRUNS - 1, &g_suite_return, SUITE_RETURN_BAUD, args);

	clock_gettime(CLOCK_MONOTONIC, &end);
	ret = __suite_print_summary(args, __perf_elapsed_ms(&start, &end) / 1000);
	g_perf_running = false;

	return ret;
}
#endif

static void __help_option(const char *option, const char *desc, const char *used_by)
{
	if (*used_by == '\0') {
		printf("  %-20s%s\n", option, desc);
	} else {
		printf("  %-20s%-40s%s\n", option, desc, used_by);
	}
}

static void help_func(void)
{
	char desc[40];

	printf("usage: uart_loopback <command> [options]\n\n");
	printf("Check that a UART reads back the data it writes. Short the TX and RX\n");
	printf("pins of the port, or use -l for the UART internal loopback.\n\n");
	printf("Commands:\n");
	printf("  start   send a fixed string every 200 ms until stop\n");
	printf("  stop    stop the start command\n");
#ifndef CONFIG_DISABLE_POLL
	printf("  perf    stream sequence-numbered frames and count lost and corrupted\n");
	printf("          frames\n");
	printf("  suite   run 1B, 1024B and 256B soak tests at each rate from %d to\n", g_suite_bauds[0]);
	printf("          %d bps and report the max stable baud rate (long run)\n", g_suite_bauds[SUITE_NBAUDS - 1]);
#endif
	printf("  help    show this help\n\n");
	printf("%-62s%s\n", "Options:", "used by");
	snprintf(desc, sizeof(desc), "ttyS[n] port number (default: %d)", CONFIG_EXAMPLES_UART_LOOPBACK_PORT);
	__help_option("-p, --port <n>", desc, "start" HELP_PERF_SUITE);
	__help_option("-b, --baud <rate>", "baud rate", "start" HELP_PERF);
	snprintf(desc, sizeof(desc), "(start: current rate, perf: %d)", PERF_DEFAULT_BAUD);
	__help_option("", desc, "");
	__help_option("-l, --internal", "UART internal loopback (default: off)", "start" HELP_PERF_SUITE);
#ifndef CONFIG_DISABLE_POLL
	snprintf(desc, sizeof(desc), "payload bytes, 1~%d (default: %d)", PERF_MAX_PAYLOAD, PERF_DEFAULT_PAYLOAD);
	__help_option("-s, --size <bytes>", desc, "perf");
	snprintf(desc, sizeof(desc), "number of frames (default: %d)", PERF_DEFAULT_COUNT);
	__help_option("-n, --count <n>", desc, "perf");
#endif
}

/****************************************************************************
 * Public functions
 ****************************************************************************/
static int uart_loopback_task(int argc, char *argv[])
{
	struct loopback_args_s *args = &g_start_args;
	char port[UART_DEV_PATH_MAX_LEN] = {'\0'};
	struct termios saved;
	pthread_t tx_tid;
	pthread_t rx_tid;
	int port_num = args->port;
	bool baud_set = false;
	bool loopback_set = false;
	int fd = -1;
	int ret;

	memset(&saved, 0, sizeof(saved));

	printf("######################### UART loopback test START #########################\n");

	/* Without -b or -l, leave the port settings as they are */

	if (args->baud > 0 || args->internal) {
		snprintf(port, UART_DEV_PATH_MAX_LEN, UART_DEV_PATH, port_num);
		fd = open(port, O_RDWR | O_NOCTTY);
		if (fd < 0) {
			printf("Fail to open %s(%d):\n", port, get_errno());
			goto errout;
		}

		if (args->baud > 0) {
			ret = __config_port(fd, args->baud, false, &saved);
			if (ret < 0) {
				printf("Fail to set %s to %d bps(%d):\n", port, args->baud, ret);
				goto errout;
			}
			baud_set = true;
			printf("UART %s: %d bps\n", port, args->baud);
		}

		if (args->internal) {
			ret = __set_loopback(fd, true);
			if (ret < 0) {
				printf("Fail to enable the internal loopback of %s(%d):\n", port, ret);
				goto errout;
			}
			loopback_set = true;
			printf("UART %s: internal loopback\n", port);
		}
	}

	if (pthread_create(&rx_tid, NULL, (pthread_startroutine_t)uart_rx_loop, (void *)port_num) < 0) {
		printf("Fail to create rx pthread(%d):\n", get_errno());
		goto errout;
	}
	(void)pthread_setname_np(rx_tid, "uart_loopback_rx");

	if (pthread_create(&tx_tid, NULL, (pthread_startroutine_t)uart_tx_loop, (void *)port_num) < 0) {
		printf("Fail to create tx pthread(%d):\n", get_errno());
		pthread_cancel(rx_tid);
		goto errout;
	}
	(void)pthread_setname_np(tx_tid, "uart_loopback_tx");

	ret = pthread_join(rx_tid, NULL);
	if (ret != 0) {
		printf("Fail to join rx thread(%d):\n", ret);
	}
	ret = pthread_join(tx_tid, NULL);
	if (ret != 0) {
		printf("Fail to join tx thread(%d):\n", ret);
	}

	printf("######################### UART loopback test END ###########################\n");
	goto restore;

errout:
	/* Only before the threads run: after stop, a new start may own the flag */

	is_running = false;
	ret = -1;

restore:
	if (loopback_set) {
		(void)__set_loopback(fd, false);
	}
	if (baud_set) {
		(void)tcsetattr(fd, TCSANOW, &saved);
	}
	if (fd >= 0) {
		close(fd);
	}

	return ret;
}


#ifdef CONFIG_BUILD_KERNEL
int main(int argc, FAR char *argv[])
#else
int uart_loopback_main(int argc, char **argv)
#endif
{
	struct loopback_args_s args;
	int pid;

	if (argc < 2 || strncmp(argv[1], "help", 5) == 0) {
		help_func();
		return 0;
	}

	__init_args(&args);

	if (strncmp(argv[1], "start", 6) == 0) {
		if (__parse_args(argc, argv, OPT_PORT | OPT_BAUD | OPT_INTERNAL, &args) < 0) {
			help_func();
			return -1;
		}

		if (is_running) {
			printf("uart_loopback is already running\n");
			return 0;
		}

#ifndef CONFIG_DISABLE_POLL
		if (g_perf_running) {
			printf("uart_loopback perf is running\n");
			return 0;
		}
#endif

		is_running = true;
		g_start_args = args;

		/* The task configures the port itself when -b or -l is given */

		pid = task_create("uart_loopback_task", 100, 2048, uart_loopback_task, NULL);
		if (pid < 0) {
			printf("Fail to create uart_loopback_task task(errno %d)\n", get_errno());
			is_running = false;
			return -1;
		}

	} else if (strncmp(argv[1], "stop", 5) == 0) {
		if (__parse_args(argc, argv, 0, &args) < 0) {
			help_func();
			return -1;
		}

		if (!is_running) {
			printf("uart_loopback is not running\n");
			return 0;
		}

		is_running = false;

#ifndef CONFIG_DISABLE_POLL
	} else if (strncmp(argv[1], "perf", 5) == 0) {
		if (__parse_args(argc, argv, OPT_PORT | OPT_BAUD | OPT_INTERNAL | OPT_SIZE | OPT_COUNT, &args) < 0) {
			help_func();
			return -1;
		}
		return __perf_main(&args);
	} else if (strncmp(argv[1], "suite", 6) == 0) {
		if (__parse_args(argc, argv, OPT_PORT | OPT_INTERNAL, &args) < 0) {
			help_func();
			return -1;
		}
		return __suite_main(&args);
#endif
	} else {
		help_func();
	}

	return 0;
}

/****************************************************************************
 *
 * Copyright 2026 Samsung Electronics All Rights Reserved.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 ****************************************************************************/
/*******************************************************************************
* Modifications:
* Copyright 2026 ABOV Semiconductor Co., Ltd.
*
* This file has been modified by ABOV Semiconductor.
*
* Modifications include:
*   - Implement ADAM110 device registration and GPIO control logic
*
* Modifications by ABOV Semiconductor are licensed under the BSD-3-Clause license.
* The original portions of this file remain licensed under the Apache License, Version 2.0.
* Redistribution and use in source and binary forms, with or without modification,
* are permitted provided that the following conditions are met:
*
* 1. Redistributions of source code must retain the above copyright notice, this
* list of conditions and the following disclaimer.
*
* 2. Redistributions in binary form must reproduce the above copyright notice,
* this list of conditions and the following disclaimer in the documentation and/or
* other materials provided with the distribution.
* 
 * 3. Neither the name of the copyright holder nor the names of its contributors
* may be used to endorse or promote products derived from this software without
* specific prior written permission.
* 
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
* ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
* WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
* DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
* ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
* (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
* LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
* ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
* (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
* SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
******************************************************************************/
/****************************************************************************
 * Included Files
 ****************************************************************************/

#include <tinyara/config.h>

#include <stdbool.h>
#include <stdio.h>
#include <debug.h>
#include <assert.h>
#include <errno.h>

#include <tinyara/irq.h>
#include <tinyara/audio/adam110.h>
#include <tinyara/gpio.h>
#include "gpio_irq_api.h"

#include "objects.h"
#include "PinNames.h"
#include "gpio_api.h"

#ifdef CONFIG_AUDIO_ADAM110

/****************************************************************************
 * Pre-processor Definitions
 ****************************************************************************/

#define ADAM110_AVAILABLE_MINOR_MIN	0
#define ADAM110_AVAILABLE_MINOR_MAX	25

/* spi config */
#define ADAM110_SPI_PORT			0
#define ADAM110_SPI_BPW				8
#define ADAM110_SPI_CS				0
#define ADAM110_SPI_MODE			SPIDEV_MODE0
#define ADAM110_SPI_SAMPLE_DELAY	1

#define GPIO_DMIC_EN				PA_25

/****************************************************************************
 * Private Types
 ****************************************************************************/
struct rtl8730e_adam110_audioinfo_s {
	struct adam110_lower_s lower;
	adam110_handler_t handler;
	gpio_t dmic;
	gpio_t reset;
	gpio_irq_t data_ready;
};

/****************************************************************************
 * Private Data
 ****************************************************************************/
static struct rtl8730e_adam110_audioinfo_s g_adam110info = {
	.lower = {
		.spi_config = {
                        .bpw = ADAM110_SPI_BPW,
                        .freq = ADAM110_SPI_FREQ_HIGH,
                        .cs = ADAM110_SPI_CS,
                        .mode = ADAM110_SPI_MODE,
                },
	},

	.handler = NULL,
};

/****************************************************************************
 * Private Functions
 ****************************************************************************/

static void rtl8730e_adam110_irq_handler(uint32_t id, gpio_irq_event event)
{
	(void)event;
	/* we are using level based interrupt trigger here,
	 * so, we have to disable this particular gpio interrupt
	 * until we finish this particular interrupt related work
	 * in the HPWORK thread
	 */
	FAR char *arg = (FAR char *)id;
	gpio_irq_disable(&g_adam110info.data_ready);

	if (g_adam110info.handler != NULL) {
		g_adam110info.handler(arg);
	} else {
		gpio_irq_enable(&g_adam110info.data_ready);
	}
}

static void rtl8730e_adam110_enable_irq(bool enable)
{
	if (enable) {
		gpio_irq_enable(&g_adam110info.data_ready);
	} else {
		gpio_irq_disable(&g_adam110info.data_ready);
	}
}

static int rtl8730e_adam110_irq_attach(adam110_handler_t handler, FAR char *arg)
{
	g_adam110info.handler = handler;
	gpio_irq_init(&g_adam110info.data_ready, PA_23, rtl8730e_adam110_irq_handler, (uint32_t)arg);
	gpio_irq_set(&g_adam110info.data_ready, IRQ_HIGH, 1);
	gpio_irq_enable(&g_adam110info.data_ready);
	return OK;
}

static void rtl8730e_adam110_set_dmic(bool enable)
{
	auddbg("Enable DMIC enable : %d\n", enable);
	gpio_dir(&g_adam110info.dmic, PIN_OUTPUT);
	if (enable) {
		gpio_mode(&g_adam110info.dmic, PullUp);
		gpio_write(&g_adam110info.dmic, 1);
	} else {
		gpio_mode(&g_adam110info.dmic, PullDown);
		gpio_write(&g_adam110info.dmic, 0);
	}
}

static void rtl8730e_adam110_reset(void)
{
	gpio_dir(&g_adam110info.reset, PIN_OUTPUT);
	gpio_mode(&g_adam110info.reset, PullDown);
	gpio_write(&g_adam110info.reset, 0);
	up_mdelay(20);

	gpio_mode(&g_adam110info.reset, PullUp);
	gpio_write(&g_adam110info.reset, 1);
	up_mdelay(21);
}

static void rtl8730e_adam110_set_sample_delay(FAR struct spi_dev_s *dev, int freq)
{
	if (freq == ADAM110_SPI_FREQ_HIGH) {
		up_spi_sample_delay(dev, ADAM110_SPI_SAMPLE_DELAY);
	}
}

#ifdef CONFIG_PM
static void rtl8730e_adam110_pm(bool sleep)
{	
	/* h/w specific things to be done if required */
	if (sleep) {
		audvdbg("board entering sleep\n");
	} else {
		audvdbg("board wakeup\n");
	}
}
#endif

/****************************************************************************
 * Public Functions
 ****************************************************************************/

/****************************************************************************
 * Name: rtl8730e_adam110_initialize
 *
 * Description:
 *   This function is called by platform-specific, setup logic to configure
 *   and register the ADAM110 device.  This function will register the driver
 *   as /dev/adam110[x] where x is determined by the minor device number.
 *
 * Input Parameters:
 *   minor - The input device minor number
 *
 * Returned Value:
 *   Zero is returned on success.  Otherwise, a negated errno value is
 *   returned to indicate the nature of the failure.
 *
 ****************************************************************************/
int rtl8730e_adam110_initialize(int minor)
{
	FAR struct audio_lowerhalf_s *adam110;
	static bool initialized = false;
	char devname[12];
	int ret = OK;

	audvdbg("minor %d\n", minor);
	DEBUGASSERT(minor >= ADAM110_AVAILABLE_MINOR_MIN && minor <= ADAM110_AVAILABLE_MINOR_MAX);

	/* Have we already initialized?  Since we never uninitialize we must prevent
	 * multiple initializations.  This is necessary, for example, when the
	 * touchscreen example is used as a built-in application in NSH and can be
	 * called numerous time.  It will attempt to initialize each time.
	 */

	if (!initialized) {

		g_adam110info.lower.attach = rtl8730e_adam110_irq_attach;
		g_adam110info.lower.irq_enable = rtl8730e_adam110_enable_irq;
		g_adam110info.lower.set_dmic = rtl8730e_adam110_set_dmic;
		g_adam110info.lower.set_sample_delay = rtl8730e_adam110_set_sample_delay;
		gpio_init(&g_adam110info.dmic, GPIO_DMIC_EN);
		gpio_init(&g_adam110info.reset, PA_24);
		rtl8730e_adam110_reset();
		rtl8730e_adam110_set_dmic(false);
#ifdef CONFIG_PM
		g_adam110info.lower.set_pm_state = rtl8730e_adam110_pm;
#endif
		g_adam110info.lower.reset = rtl8730e_adam110_reset;

		/* currently spi 0 is only attached to AI SoC, so no
		 * need to change the spi config as we are dealing with
		 * only 1 slave, if we add more slaves, parameters below
		 * should be set always before the transfers and must be
		 * passed to lower level using spi_config in adam110_lower_s.
		 */
		FAR struct spi_dev_s *spi = up_spiinitialize(ADAM110_SPI_PORT);
		if (!spi) {
			auddbg("spi init failed!\n");
			return ERROR;
		}

		adam110 = (struct audio_lowerhalf_s *)adam110_lowerhalf_initialize(spi, &g_adam110info.lower);
		if (adam110 == NULL) {
			return ERROR;
		}

		snprintf(devname, sizeof(devname), "pcmC%uD%u%c", minor, 0, 'c');
		ret = audio_register(devname, adam110);
		
		initialized = true;
	}

	return ret;
}
#endif


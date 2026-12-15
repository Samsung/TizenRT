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
#include <sys/types.h>
#include <sys/ioctl.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <unistd.h>
#include <semaphore.h>
#include <queue.h>
#include <errno.h>
#include <fixedmath.h>
#include <debug.h>
#include <sys/stat.h>
#include <cJSON.h>
#include <fcntl.h>
#include <tinyara/kmalloc.h>
#include <tinyara/fs/ioctl.h>
#include <tinyara/audio/i2s.h>
#include <tinyara/audio/audio.h>
#include <tinyara/audio/syu645b.h>
#include <tinyara/math.h>
#include <math.h>
#include <tinyara/i2c.h>

#include "syu645b.h"
#include "syu645bscripts.h"
#ifdef CONFIG_PM
#include <tinyara/pm/pm.h>
#endif

#define BYTE_TO_BIT_FACTOR           8
#define SEC_TO_MSEC_FACTOR	     1000

#define PROD_EQUALIZE_ENCODE_JSON_PATH "/mnt/script.json"
#define EQUALIZER_PRESET_LEN 11
#define EQUALIZER_PRESET_MAX 0xffffffff

/* Default configuration values */

/*
 * It's good to match the buffer size with i2s DMA page size
 */
#ifndef CONFIG_SYU645B_BUFFER_SIZE
#define CONFIG_SYU645B_BUFFER_SIZE       8192
#endif

#ifndef CONFIG_SYU645B_NUM_BUFFERS
#define CONFIG_SYU645B_NUM_BUFFERS       4
#endif

/****************************************************************************
 * Private Data
 ****************************************************************************/

static const struct audio_ops_s g_audioops = {
	.getcaps = syu645b_getcaps,             /* getcaps        */
	.configure = syu645b_configure,         /* configure      */
	.shutdown = syu645b_shutdown,           /* shutdown       */
	.start = syu645b_start,                 /* start          */
#ifndef CONFIG_AUDIO_EXCLUDE_STOP
	.stop = syu645b_stop,                   /* stop           */
#endif
#ifndef CONFIG_AUDIO_EXCLUDE_PAUSE_RESUME
	.pause = syu645b_pause,                 /* pause          */
	.resume = syu645b_resume,               /* resume         */
#endif
	.allocbuffer = NULL,                    /* allocbuffer    */
	.freebuffer = NULL,                     /* freebuffer     */
	.enqueuebuffer = syu645b_enqueuebuffer, /* enqueue_buffer */
	.cancelbuffer = syu645b_cancelbuffer,   /* cancel_buffer  */
	.ioctl = syu645b_ioctl,                 /* ioctl          */
	.read = NULL,                           /* read           */
	.write = NULL,                          /* write          */
	.reserve = syu645b_reserve,             /* reserve        */
	.release = syu645b_release,             /* release        */
};

static cJSON *gJSON = NULL;

static void syu645b_reset_config(FAR struct syu645b_dev_s *priv);
static void syu645b_hw_reset_config(FAR struct syu645b_dev_s *priv);
static int syu645b_set_equalizer(FAR struct syu645b_dev_s *priv, uint32_t preset);
static int parse_equalizer_metadata_json(void);
static int dec_to_hex_string(uint32_t decimal, char *hexadecimal);
static int string_to_script(char *string, t_codec_init_script_entry *script);
static int syu645b_set_basic_equalizer(FAR struct syu645b_dev_s *priv, bool set_volume);

#ifdef CONFIG_PM
static struct syu645b_dev_s *g_syu645b;
static void syu645b_pm_notify(struct pm_callback_s *cb, enum pm_state_e pmstate);
static int syu645b_pm_prepare(struct pm_callback_s *cb, enum pm_state_e pmstate);
static struct pm_callback_s g_pm_syu645b_cb ={
	.notify  = syu645b_pm_notify,
	.prepare = syu645b_pm_prepare,
};
#endif

static int syu645b_readreg_nbyte(FAR struct syu645b_dev_s *priv, uint8_t regaddr, uint8_t *regval, int nbytes)
{
	FAR struct i2c_dev_s *dev = priv->i2c;
	FAR struct i2c_config_s *syu645b_i2c_config = &(priv->lower->i2c_config);
	uint8_t reg_w[1];
	reg_w[0] = regaddr;
	int ret = i2c_write(dev, syu645b_i2c_config, reg_w, 1);
	if (ret != 1) {
		auddbg("Error, cannot read reg %x\n", regaddr);
		return ERROR;
	}
	ret =  i2c_read(dev, syu645b_i2c_config, regval, nbytes);
	if (ret != nbytes) {
		auddbg("Error, cannot read reg %x\n", regaddr);
		return ERROR;
	}
	return OK;
}

/************************************************************************************
 * Name: syu645b_exec_i2c_script
 *
 * Description:
 *   Executes given script through i2c to configure SYU645B device.
 *
 ************************************************************************************/

static int syu645b_exec_i2c_script(FAR struct syu645b_dev_s *priv, t_codec_init_script_entry *script, uint32_t size)
{
	uint32_t i;
	uint16_t ret = 0;
	uint8_t reg[SYU645B_REG_DATA_TYPE_MAX];
	FAR struct i2c_dev_s *dev = priv->i2c;
	FAR struct i2c_config_s *syu645b_i2c_config = &(priv->lower->i2c_config);

	for (i = 0; i < size; i++) {
		reg[0] = script[i].addr;
		for (int j = 1; j < script[i].type; j++) {
			reg[j] = script[i].val[j - 1];
		}
		ret = i2c_write(dev, syu645b_i2c_config, (uint8_t *)reg, script[i].type);
		if (ret < script[i].type) {
			auddbg("Error, cannot write to reg addr 0x%x, ret = %d\n", script[i].addr, ret);
			break;
		}
		if (script[i].delay > 0) {
			up_mdelay(script[i].delay);
		}
	}
	return ret;
}

/************************************************************************************
 * Name: syu645b_takesem
 *
 * Description:
 *  Take a semaphore count, handling the nasty EINTR return if we are interrupted
 *  by a signal.
 *
 ************************************************************************************/
static void syu645b_takesem(sem_t *sem)
{
	int ret;

	do {
		ret = sem_wait(sem);
		DEBUGASSERT(ret == 0 || errno == EINTR);
	} while (ret < 0);
}

/************************************************************************************
 * Name: syu645b_pwm_shutdown
 *
 * Description:
 *   if shudown is true, enter all channels to shutdown. Otherwise exit from shutdown.
 *
 ************************************************************************************/
static void syu645b_pwm_shutdown(FAR struct syu645b_dev_s *priv, bool shutdown)
{
	if (shutdown) {
		syu645b_exec_i2c_script(priv, codec_shutdown_script, sizeof(codec_shutdown_script) / sizeof(t_codec_init_script_entry));
	} else {
		/* it takes about 80us until LRCK become stable. Hence add 1ms of delay */
		up_mdelay(1);
		syu645b_exec_i2c_script(priv, codec_startup_script, sizeof(codec_startup_script) / sizeof(t_codec_init_script_entry));
	}
}


#ifndef CONFIG_AUDIO_EXCLUDE_VOLUME
/************************************************************************************
 * Name: syu645b_setmute
 *
 * Description:
 *   Set or unset Mute
 *
 ************************************************************************************/
static void syu645b_setmute(FAR struct syu645b_dev_s *priv, bool mute)
{
	audvdbg("mute : %d\n", mute);
	if (mute) {
		syu645b_exec_i2c_script(priv, codec_init_mute_on_script, sizeof(codec_init_mute_on_script) / sizeof(t_codec_init_script_entry));
	} else{
		syu645b_exec_i2c_script(priv, codec_init_mute_off_script, sizeof(codec_init_mute_off_script) / sizeof(t_codec_init_script_entry));
	}
}

/************************************************************************************
 * Name: syu645b_setvolume
 *
 * Description:
 *   Set the right and left volume values in the SYU645B device based on the current
 *   volume and balance settings.
 *
 ************************************************************************************/
static void syu645b_setvolume(FAR struct syu645b_dev_s *priv)
{
	/* if no audio device object return */
	if (!priv) {
		auddbg("Error, Device's private data Not available\n");
		return;
	}
	uint8_t max = priv->max_volume - SYU645B_HW_VOL_MIN_BOUND;
	float bound = (float)max / 100;
	bound = (float)(bound * priv->volume);
	uint16_t val = (int)(bound + SYU645B_HW_VOL_MIN_BOUND);
	audvdbg("volume = %d val : %d mute=%u\n", priv->volume, val, priv->mute);

	if (priv->volume == 0) {
		codec_set_left_right_volume_script[0].val[0] = 0;
		codec_set_left_right_volume_script[1].val[0] = 0;
	} else {
		/* Linear approximation is done to convert media volume to hardware volume */
		codec_set_left_right_volume_script[0].val[0] = val;
		codec_set_left_right_volume_script[1].val[0] = val;
	}
	priv->mute = false;
	if (priv->running) {
		syu645b_setmute(priv, false);
	}
	syu645b_exec_i2c_script(priv, codec_set_left_right_volume_script, sizeof(codec_set_left_right_volume_script) / sizeof(t_codec_init_script_entry));
}

static void syu645_set_mixer_gain(FAR struct syu645b_dev_s *priv, uint8_t *gain)
{
	// ToDo: Handle channel polarity in future. By default, it is 0.
	for (uint8_t i = 0; i < SYU645B_NMIXER_GAIN_COEFF; i++) {
		codec_set_mixer_gain_script[0].val[i] = gain[i];
	}
	syu645b_exec_i2c_script(priv, codec_set_mixer_gain_script, sizeof(codec_set_mixer_gain_script) / sizeof(t_codec_init_script_entry));
}
#endif                                                  /* CONFIG_AUDIO_EXCLUDE_VOLUME */

/************************************************************************************
 * Name: syu645b_setbass
 *
 * Description:
 *   Set the bass level.
 *
 *   The level and range are in whole percentage levels (0-100).
 *
 ************************************************************************************/
#ifndef CONFIG_AUDIO_EXCLUDE_TONE
static void syu645b_setbass(FAR struct syu645b_dev_s *priv, uint8_t bass)
{
	audvdbg("bass=%u\n", bass);
}
#endif

/************************************************************************************
 * Name: syu645b_settreble
 *
 * Description:
 *   Set the treble level .
 *
 *   The level and range are in whole percentage levels (0-100).
 *
 ************************************************************************************/
#ifndef CONFIG_AUDIO_EXCLUDE_TONE
static void syu645b_settreble(FAR struct syu645b_dev_s *priv, uint8_t treble)
{
	audvdbg("treble=%u\n", treble);
}
#endif

/****************************************************************************
 * Name: syu645b_set_i2s_datawidth
 *
 * Description:
 *   Set the 8- 16- 24- bit data modes
 *
 ****************************************************************************/
static void syu645b_set_i2s_datawidth(FAR struct syu645b_dev_s *priv)
{
	/* if no audio device object return */
	if (!priv) {
		auddbg("Error, Device's private data Not available\n");
		return;
	}

	I2S_TXDATAWIDTH(priv->i2s, priv->bpsamp);
}

/****************************************************************************
 * Name: syu645b_set_i2s_samplerate
 *
 * Description:
 *
 ****************************************************************************/
static void syu645b_set_i2s_samplerate(FAR struct syu645b_dev_s *priv)
{
	/* if no audio device object return */
	if (!priv) {
		auddbg("Error, Device's private data Not available\n");
		return;
	}
	I2S_TXSAMPLERATE(priv->i2s, priv->samprate);
}

/****************************************************************************
 * Name: syu645b_getcaps
 *
 * Description:
 *   Get the audio device capabilities
 *
 ****************************************************************************/
static int syu645b_getcaps(FAR struct audio_lowerhalf_s *dev, int type, FAR struct audio_caps_s *caps)
{
#if !defined(CONFIG_AUDIO_EXCLUDE_VOLUME) || !defined(CONFIG_AUDIO_EXCLUDE_TONE)
	FAR struct syu645b_dev_s *priv = (FAR struct syu645b_dev_s *)dev;
#endif
	/* Validate the structure */
	DEBUGASSERT(caps && caps->ac_len >= sizeof(struct audio_caps_s));
	audvdbg("type=%d ac_type=%d\n", type, caps->ac_type);

	/* Fill in the caller's structure based on requested info */
	caps->ac_controls.w = 0;

	switch (caps->ac_type) {
	/* Caller is querying for the types of units we support */
	case AUDIO_TYPE_QUERY:

		/* Provide our overall capabilities.  The interfacing software
		 * must then call us back for specific info for each capability.
		 */
		caps->ac_channels = SYU645B_CHANNELS;	/* Stereo output */

		switch (caps->ac_subtype) {
		case AUDIO_TYPE_QUERY:
			/* We don't decode any formats!  Only something above us in
			 * the audio stream can perform decoding on our behalf.
			 */

			/* The types of audio units we implement */
			caps->ac_controls.b[0] = AUDIO_TYPE_OUTPUT | AUDIO_TYPE_FEATURE;

			break;

		default:
			caps->ac_controls.b[0] = AUDIO_SUBFMT_END;
			break;
		}

		break;

	/* Provide capabilities of our INPUT & OUTPUT unit */
	case AUDIO_TYPE_OUTPUT:
		caps->ac_channels = SYU645B_CHANNELS;
		switch (caps->ac_subtype) {
		case AUDIO_TYPE_QUERY:
			/* Report the Sample rates we support */
			caps->ac_controls.b[0] = AUDIO_SAMP_RATE_TYPE_48K;
			break;

		case AUDIO_FMT_MP3:
		case AUDIO_FMT_WMA:
		case AUDIO_FMT_PCM:
			break;

		default:
			break;
		}

		break;

	/* Provide capabilities of our FEATURE units */
	case AUDIO_TYPE_FEATURE:
		switch (caps->ac_subtype) {
		case AUDIO_FU_VOLUME:
			caps->ac_controls.hw[0] = priv->max_volume;
			caps->ac_controls.hw[1] = priv->volume;
			break;
		case AUDIO_FU_MIXER_GAIN:
			caps->ac_controls.b[0] = priv->mixer_gain[0];
			caps->ac_controls.b[1] = priv->mixer_gain[1];
			caps->ac_controls.b[2] = priv->min_mixer_gain;
			caps->ac_controls.b[3] = priv->max_mixer_gain;
			break;
		case AUDIO_FU_UNDEF:
			/* If the sub-type is UNDEF, then report the Feature Units we support */
			/* Fill in the ac_controls section with the Feature Units we have */
			caps->ac_controls.b[0] = AUDIO_FU_VOLUME;
			caps->ac_controls.b[1] = AUDIO_FU_BALANCE >> 8;
			break;
		default:
			/* TODO:  Do we need to provide specific info for the Feature Units,
			 * such as volume setting ranges, etc.?
			 */
			break;
		}

		break;

	/* All others we don't support */
	default:
		/* Zero out the fields to indicate no support */
		caps->ac_subtype = 0;
		caps->ac_channels = 0;

		break;
	}

	/* Return the length of the audio_caps_s struct for validation of
	 * proper Audio device type.
	 */
	return caps->ac_len;
}

/****************************************************************************
 * Name: syu645b_configure
 *
 * Description:
 *   Configure the audio device for the specified  mode of operation.
 *
 ****************************************************************************/
#ifdef CONFIG_AUDIO_MULTI_SESSION
static int syu645b_configure(FAR struct audio_lowerhalf_s *dev, FAR void *session, FAR const struct audio_caps_s *caps)
#else
static int syu645b_configure(FAR struct audio_lowerhalf_s *dev, FAR const struct audio_caps_s *caps)
#endif
{
#if !defined(CONFIG_AUDIO_EXCLUDE_VOLUME) || !defined(CONFIG_AUDIO_EXCLUDE_TONE)
	FAR struct syu645b_dev_s *priv = (FAR struct syu645b_dev_s *)dev;
#endif
	int ret = OK;

	DEBUGASSERT(priv && caps);
	audvdbg("ac_type: %d\n", caps->ac_type);

	/* SYU645B supports on the fly changes for almost all changes
	   so no need to do anything. But if any issue, worth looking here */

	switch (caps->ac_type) {
	case AUDIO_TYPE_FEATURE:
		audvdbg("  AUDIO_TYPE_FEATURE\n");

		/* Inner swich case: Process based on Feature Unit */
		switch (caps->ac_format.hw) {
#ifndef CONFIG_AUDIO_EXCLUDE_VOLUME
		case AUDIO_FU_VOLUME: {
			/* Set the volume */
			uint16_t volume = caps->ac_controls.hw[0];
			audvdbg("    Volume: %d\n", volume);
			priv->volume = volume;
			syu645b_setvolume(priv);
		}
		break;
		case AUDIO_FU_MUTE: {
			/* Mute or unmute:	true(1) or false(0) */
			bool mute = caps->ac_controls.b[0];
			audvdbg("mute: 0x%x\n", mute);
			priv->mute = mute;
			syu645b_setmute(priv, mute);
		}
		break;
		case AUDIO_FU_MIXER_GAIN: {
			uint8_t gain[SYU645B_NMIXER_GAIN_COEFF] = {
				caps->ac_controls.b[0],
				caps->ac_controls.b[1],
				caps->ac_controls.b[2],
				caps->ac_controls.b[3]
			};
			syu645_set_mixer_gain(priv, gain);
		}
		break;
#endif							/* CONFIG_AUDIO_EXCLUDE_VOLUME */
		case AUDIO_FU_EQUALIZER: {
			uint32_t preset = caps->ac_controls.w;
			ret = syu645b_set_equalizer(priv, preset);
		}
		break;
		default:
			auddbg("    ERROR: Unrecognized feature unit\n");
			ret = -ENOSYS;
			break;
		}
		break;					/* Break for inner switch case */
	case AUDIO_TYPE_OUTPUT:
		audvdbg("  AUDIO_TYPE :%s\n", caps->ac_type == AUDIO_TYPE_INPUT ? "INPUT" : "OUTPUT");
		/* Verify that all of the requested values are supported */
		ret = -EDOM;
		if (caps->ac_channels != SYU645B_CHANNELS) {
			auddbg("ERROR: Unsupported number of channels: %d\n", caps->ac_channels);
			break;
		}

		if (caps->ac_controls.b[2] != SYU645B_BPSAMP) {
			auddbg("ERROR: Unsupported bits per sample: %d\n", caps->ac_controls.b[2]);
			break;
		}

		/* Save the current stream configuration */
		priv->samprate = caps->ac_controls.hw[0];
		priv->nchannels = caps->ac_channels;
		priv->bpsamp = caps->ac_controls.b[2];

		audvdbg("    Number of channels: 0x%x\n", priv->nchannels);
		audvdbg("    Sample rate:        0x%x\n", priv->samprate);
		audvdbg("    Sample width:       0x%x\n", priv->bpsamp);

		/* Below is actually not good s/w structure but amp is tightly related to ndp120 due to AEC...*/
#ifndef CONFIG_AUDIO_NDP120
		/* Reconfigure the FLL to support the resulting number or channels,
		 * bits per sample, and bitrate.
		 */
		syu645b_set_i2s_samplerate(priv);
		syu645b_set_i2s_datawidth(priv);

		if (priv->samprate == AUDIO_SAMP_RATE_32K) {
			syu645b_exec_i2c_script(priv, codec_set_samprate_32k_script, sizeof(codec_set_samprate_32k_script) / sizeof(t_codec_init_script_entry));
		} else if (priv->samprate == AUDIO_SAMP_RATE_44K) {
			syu645b_exec_i2c_script(priv, codec_set_samprate_44k_script, sizeof(codec_set_samprate_44k_script) / sizeof(t_codec_init_script_entry));
		} else if (priv->samprate == AUDIO_SAMP_RATE_48K) {
			syu645b_exec_i2c_script(priv, codec_set_samprate_48k_script, sizeof(codec_set_samprate_48k_script) / sizeof(t_codec_init_script_entry));
		} else if (priv->samprate == AUDIO_SAMP_RATE_96K) {
			syu645b_exec_i2c_script(priv, codec_set_samprate_96k_script, sizeof(codec_set_samprate_96k_script) / sizeof(t_codec_init_script_entry));
		} else {
			auddbg("ERROR: Unsupported sample rate: %d\n", priv->samprate);
		}
#endif
		ret = OK;
		break;

	case AUDIO_TYPE_PROCESSING:
		break;

	default:
		break;
	}
	return ret;
}

/****************************************************************************
 * Name: syu645b_shutdown
 *
 * Description:
 *   Shutdown the SYU645B chip and put it in the lowest power state possible.
 *
 ****************************************************************************/
static int syu645b_shutdown(FAR struct audio_lowerhalf_s *dev)
{
	FAR struct syu645b_dev_s *priv = (FAR struct syu645b_dev_s *)dev;

	DEBUGASSERT(priv);

	if (!priv) {
		return -EINVAL;
	}

	/* First disable interrupts */
	syu645b_takesem(&priv->devsem);

	if (priv->running) {
		/* pwm shutdown and then stop i2s */
		syu645b_exec_i2c_script(priv, codec_shutdown_script, sizeof(codec_shutdown_script) / sizeof(t_codec_init_script_entry));
		I2S_STOP(priv->i2s, I2S_TX);
		priv->running = false;
	}
	priv->paused = false;
	syu645b_givesem(&priv->devsem);

	/* Now issue a software reset.  This puts all SYU645B registers back in
	 * their default state.
	 */

	return OK;
}

/****************************************************************************
 * Name: syu645b_io_err_cb
 *
 * Description:
 *   Callback function for io error
 *
 ****************************************************************************/
static void syu645b_io_err_cb(FAR struct i2s_dev_s *dev, FAR void *arg, int flags)
{
	FAR struct syu645b_dev_s *priv = (FAR struct syu645b_dev_s *)arg;

	/* Call upper callback, let it post msg to user q
	 * apb is set NULL, okay? Rethink
	 */
	if (priv && priv->dev.upper) {
		priv->dev.upper(priv->dev.priv, AUDIO_CALLBACK_IOERR, NULL, flags);
	}

}

/****************************************************************************
 * Name: syu645b_start
 *
 * Description:
 *   Start the configured operation (audio streaming, volume enabled, etc.).
 *
 ****************************************************************************/

#ifdef CONFIG_AUDIO_MULTI_SESSION
static int syu645b_start(FAR struct audio_lowerhalf_s *dev, FAR void *session)
#else
static int syu645b_start(FAR struct audio_lowerhalf_s *dev)
#endif
{
	FAR struct syu645b_dev_s *priv = (FAR struct syu645b_dev_s *)dev;

	if (!priv) {
		return -EINVAL;
	}

	audvdbg(" syu645b_start Entry\n");
	syu645b_takesem(&priv->devsem);
	if (priv->running) {
		goto ub_start_withsem;
	}

	/* Register cb for io error */
	I2S_ERR_CB_REG(priv->i2s, syu645b_io_err_cb, priv);

	/* Finally set syu645b to be running */
	priv->running = true;

	/* Restore mute status */
	syu645b_setmute(priv, priv->mute);

#ifndef CONFIG_AUDIO_EXCLUDE_VOLUME
	if (!priv->mute) {
		syu645b_setvolume(priv);
	}
#endif
	/* Exit reduced power modes of operation */
	/* REVISIT */

ub_start_withsem:

	syu645b_givesem(&priv->devsem);
	return OK;
}

/****************************************************************************
 * Name: syu645b_stop
 *
 * Description: Stop the configured operation (audio streaming, volume
 *              disabled, etc.).
 *
 ****************************************************************************/

#ifndef CONFIG_AUDIO_EXCLUDE_STOP
#ifdef CONFIG_AUDIO_MULTI_SESSION
static int syu645b_stop(FAR struct audio_lowerhalf_s *dev, FAR void *session)
#else
static int syu645b_stop(FAR struct audio_lowerhalf_s *dev)
#endif
{
	FAR struct syu645b_dev_s *priv = (FAR struct syu645b_dev_s *)dev;

	if (!priv) {
		return -EINVAL;
	}
	audvdbg("syu645b_stop Entry\n");
	syu645b_takesem(&priv->devsem);
	/* pwm shutdown and then stop i2s */
	syu645b_pwm_shutdown(priv, true);
	I2S_STOP(priv->i2s, I2S_TX);

	priv->running = false;
	syu645b_givesem(&priv->devsem);

	/* Enter into a reduced power usage mode */
	/* REVISIT: */

	return OK;
}
#endif

/****************************************************************************
 * Name: syu645b_pause
 *
 * Description: Pauses the playback.
 *
 ****************************************************************************/
#ifndef CONFIG_AUDIO_EXCLUDE_PAUSE_RESUME
#ifdef CONFIG_AUDIO_MULTI_SESSION
static int syu645b_pause(FAR struct audio_lowerhalf_s *dev, FAR void *session)
#else
static int syu645b_pause(FAR struct audio_lowerhalf_s *dev)
#endif
{
	FAR struct syu645b_dev_s *priv = (FAR struct syu645b_dev_s *)dev;

	if (!priv) {
		return -EINVAL;
	}
	audvdbg(" syu645b_pause Entry\n");
	syu645b_takesem(&priv->devsem);

	if (priv->running && !priv->paused) {
		/* Disable interrupts to prevent us from suppling any more data */

		priv->paused = true;
		/* pwm shutdown and then pause i2s */
		syu645b_pwm_shutdown(priv, true);
		I2S_PAUSE(priv->i2s, I2S_TX);
	}

	syu645b_givesem(&priv->devsem);

	return OK;
}
#endif							/* CONFIG_AUDIO_EXCLUDE_PAUSE_RESUME */

/****************************************************************************
 * Name: syu645b_resume
 *
 * Description: Resumes the playback.
 *
 ****************************************************************************/
#ifndef CONFIG_AUDIO_EXCLUDE_PAUSE_RESUME
#ifdef CONFIG_AUDIO_MULTI_SESSION
static int syu645b_resume(FAR struct audio_lowerhalf_s *dev, FAR void *session)
#else
static int syu645b_resume(FAR struct audio_lowerhalf_s *dev)
#endif
{
	FAR struct syu645b_dev_s *priv = (FAR struct syu645b_dev_s *)dev;

	if (!priv) {
		return -EINVAL;
	}

	audvdbg(" syu645b_resume Entry\n");
	syu645b_takesem(&priv->devsem);

	if (priv->running && priv->paused) {
		priv->paused = false;
#ifndef CONFIG_AUDIO_EXCLUDE_VOLUME
		if (!priv->mute) {
			syu645b_setvolume(priv);
		}
#endif
		I2S_RESUME(priv->i2s, I2S_TX);
	}

	syu645b_givesem(&priv->devsem);
	return OK;
}
#endif							/* CONFIG_AUDIO_EXCLUDE_PAUSE_RESUME */

/****************************************************************************
 * Name: syu645b_rxcallback
 *
 * Description: Called when I2S filled a buffer. No recycling mechanism now.
 *
 ****************************************************************************/

static void syu645b_txcallback(FAR struct i2s_dev_s *dev, FAR struct ap_buffer_s *apb, FAR void *arg, int result)
{
	FAR struct syu645b_dev_s *priv = (FAR struct syu645b_dev_s *)arg;

	DEBUGASSERT(priv && apb);

	syu645b_takesem(&priv->devsem);

	/* Call upper callback, let it post msg to user q */
	priv->dev.upper(priv->dev.priv, AUDIO_CALLBACK_DEQUEUE, apb, OK);

	syu645b_givesem(&priv->devsem);
}

/****************************************************************************
 * Name: syu645b_enqueuebuffer
 *
 * Description: Enqueue an Audio Pipeline Buffer for playback/ processing.
 *
 ****************************************************************************/
static int syu645b_enqueuebuffer(FAR struct audio_lowerhalf_s *dev, FAR struct ap_buffer_s *apb)
{
	FAR struct syu645b_dev_s *priv = (FAR struct syu645b_dev_s *)dev;
	int ret;
	uint32_t timeout;

	if (!priv || !apb) {
		return -EINVAL;
	}

	/* Converting buffer size from bytes to bits 
	 * and then calculating the i2s transfer time 
	 * and adding 10 ms as an offset for timeout */
	timeout = (CONFIG_SYU645B_BUFFER_SIZE * CONFIG_SYU645B_NUM_BUFFERS * BYTE_TO_BIT_FACTOR * SEC_TO_MSEC_FACTOR) / (priv->samprate * priv->nchannels * priv->bpsamp) + I2S_TIMEOUT_OFFSET_MS;

#ifdef CONFIG_PM
	pm_timedsuspend(pm_domain_register("AUDIO"), timeout);
#endif
	ret = I2S_SEND(priv->i2s, apb, syu645b_txcallback, priv, timeout);

	return ret;
}

/****************************************************************************
 * Name: syu645b_cancelbuffer
 *
 * Description: Called when an enqueued buffer is being cancelled.
 *
 ****************************************************************************/
static int syu645b_cancelbuffer(FAR struct audio_lowerhalf_s *dev, FAR struct ap_buffer_s *apb)
{
	audvdbg("apb=%p\n", apb);
	/* Need to add logic here */
	return OK;
}

/****************************************************************************
 * Name: syu645b_ioctl
 *
 * Description: Perform a device ioctl
 *
 ****************************************************************************/
static int syu645b_ioctl(FAR struct audio_lowerhalf_s *dev, int cmd, unsigned long arg)
{
	FAR struct ap_buffer_info_s *bufinfo;
	FAR struct syu645b_dev_s *priv = (FAR struct syu645b_dev_s *)dev;

	if (!priv) {
		return -EINVAL;
	}

	/* Deal with ioctls passed from the upper-half driver */

	switch (cmd) {

	case AUDIOIOC_PREPARE: {
		audvdbg("AUDIOIOC_PREPARE: syu645b prepare\n");

		/* Take semaphore */
		syu645b_takesem(&priv->devsem);

		if (priv->running && !priv->paused) {

			/* Pause i2s channel */
			I2S_PAUSE(priv->i2s, I2S_TX);

			/* Resume I2S */
			I2S_RESUME(priv->i2s, I2S_TX);
		}
		syu645b_pwm_shutdown(priv, false);
		/* Give semaphore */
		syu645b_givesem(&priv->devsem);
	}
	break;
	case AUDIOIOC_HWRESET: {
		/* REVISIT:  Should we completely re-initialize the chip?   We
		 * can't just issue a software reset; that would puts all SYU645B
		 * registers back in their default state.
		 */

		audvdbg("AUDIOIOC_HWRESET:\n");
		syu645b_hw_reset_config(priv);
	}
	break;

		/* Report our preferred buffer size and quantity */

	case AUDIOIOC_GETBUFFERINFO: {
		/* Report our preferred buffer size and quantity */
		audvdbg("AUDIOIOC_GETBUFFERINFO:\n");

		if (arg == 0) {
			return -EINVAL;
		}

		/* Take semaphore */
		syu645b_takesem(&priv->devsem);
		
		bufinfo = (FAR struct ap_buffer_info_s *)arg;
#ifdef CONFIG_AUDIO_DRIVER_SPECIFIC_BUFFERS
		bufinfo->buffer_size = CONFIG_SYU645B_BUFFER_SIZE;
		bufinfo->nbuffers = CONFIG_SYU645B_NUM_BUFFERS;
#else
		bufinfo->buffer_size = CONFIG_SYU645B_BUFFER_SIZE;
		bufinfo->nbuffers = CONFIG_SYU645B_NUM_BUFFERS;
#endif
		audvdbg("buffer_size : %d nbuffers : %d\n", bufinfo->buffer_size, bufinfo->nbuffers);

		/* Give semaphore */
		syu645b_givesem(&priv->devsem);
	}
	break;


	default:
		audvdbg("syu645b_ioctl received unkown cmd 0x%x\n", cmd);
		break;
	}

	return OK;
}

/****************************************************************************
 * Name: syu645b_reserve
 *
 * Description: Reserves a session (the only one we have).
 *
 ****************************************************************************/
#ifdef CONFIG_AUDIO_MULTI_SESSION
static int syu645b_reserve(FAR struct audio_lowerhalf_s *dev, FAR void **session)
#else
static int syu645b_reserve(FAR struct audio_lowerhalf_s *dev)
#endif
{
	FAR struct syu645b_dev_s *priv = (FAR struct syu645b_dev_s *)dev;
	int ret = OK;

	if (!priv) {
		return -EINVAL;
	}

	/* Borrow the APBQ semaphore for thread sync */

	syu645b_takesem(&priv->devsem);
	if (priv->reserved) {
		ret = -EBUSY;
	} else {
		/* Initialize the session context */

#ifdef CONFIG_AUDIO_MULTI_SESSION
		*session = NULL;
#endif
		priv->inflight = 0;
		priv->running = false;
		priv->paused = false;
#ifndef CONFIG_AUDIO_EXCLUDE_STOP
		priv->terminating = false;
#endif
		priv->reserved = true;
	}

	syu645b_givesem(&priv->devsem);

	return ret;
}

/****************************************************************************
 * Name: syu645b_release
 *
 * Description: Releases the session (the only one we have).
 *
 ****************************************************************************/
#ifdef CONFIG_AUDIO_MULTI_SESSION
static int syu645b_release(FAR struct audio_lowerhalf_s *dev, FAR void *session)
#else
static int syu645b_release(FAR struct audio_lowerhalf_s *dev)
#endif
{
	FAR struct syu645b_dev_s *priv = (FAR struct syu645b_dev_s *)dev;

	if (!priv) {
		return -EINVAL;
	}
	syu645b_takesem(&priv->devsem);
	if (priv->running) {
		I2S_STOP(priv->i2s, I2S_TX);
		priv->running = false;
	}
	priv->reserved = false;
	syu645b_givesem(&priv->devsem);

	return OK;
}

/* Reset and reconfigure the SYU645B hardware */
/****************************************************************************
 * Name: syu645b_reset_config
 *
 * Description:
 *   re-initialize the SYU645B
 *
 * Input Parameters:
 *   priv - A reference to the driver state structure
 *
 * Returned Value:
 *   None
 *
 ****************************************************************************/
static void syu645b_reset_config(FAR struct syu645b_dev_s *priv)
{
	/* Put audio output back to its initial configuration */
	priv->samprate = SYU645B_DEFAULT_SAMPRATE;
	priv->nchannels = SYU645B_DEFAULT_NCHANNELS;
	priv->bpsamp = SYU645B_DEFAULT_BPSAMP;
#if !defined(CONFIG_AUDIO_EXCLUDE_VOLUME) && !defined(CONFIG_AUDIO_EXCLUDE_BALANCE)
	priv->balance = b16HALF;	/* Center balance */
#endif

	/* Software reset.	This puts all SYU645B registers back in their
	 * default state.
	 */
	(void)syu645b_exec_i2c_script(priv, codec_initial_script, sizeof(codec_initial_script) / sizeof(t_codec_init_script_entry));

	/*
	 * TODO : once setting i2s sample rate and data width is fixed by realtek, will uncomment the code,
	 * currently, the default config for i2s must be set to 48KHz and 16bit in amebasmart_i2s.c
	 *
	 *syu645b_set_i2s_samplerate(priv);
	 *syu645b_set_i2s_datawidth(priv);
	 */

	return;
}

/****************************************************************************
 * Name: syu645b_hw_reset
 *
 * Description:
 *   Reset and re-initialize the SYU645B
 *
 * Input Parameters:
 *   priv - A reference to the driver state structure
 *
 * Returned Value:
 *   None
 *
 ****************************************************************************/
static void syu645b_hw_reset(FAR struct syu645b_dev_s *priv)
{
	if (!priv) {
		return;
	}

	struct syu645b_lower_s *lower = priv->lower;

	if (lower->control_hw_reset) {
		lower->control_hw_reset(true);
		up_mdelay(100);
		lower->control_hw_reset(false);
		up_mdelay(100);
	}
}

static void syu645b_hw_reset_config(FAR struct syu645b_dev_s *priv)
{
	syu645b_hw_reset(priv);
	syu645b_reset_config(priv);
	syu645b_setmute(priv, true);
}

static int parse_equalizer_metadata_json(void) {
	int ret = OK;

	struct stat st;
	ret = stat(PROD_EQUALIZE_ENCODE_JSON_PATH, &st);
	if (ret != OK) {
		return ret;
	}

	// Todo: If the script file is large, you can use a lot of memory when you read it at once, so should set a static size so that only a certain part of it can be read and used.
	char *buffer = (char *)malloc(st.st_size + 1);
	if (!buffer) {
		return -ENOMEM;
	}
	int fd = open(PROD_EQUALIZE_ENCODE_JSON_PATH, O_RDONLY);
	if (fd == -1) {
		ret = -EBADF;
		goto err_with_buffer;
	}
	ssize_t bytesRead = read(fd, buffer, st.st_size);
	if (bytesRead == -1 || bytesRead != st.st_size) {
		ret = -EIO;
		goto err_with_fd;
	}
	gJSON = cJSON_Parse(buffer);
	if (!gJSON) {
		ret = -EIO;
		goto err_with_fd;
	}
err_with_fd:
	close(fd);
err_with_buffer:
	free(buffer);
	return ret;
}

static int dec_to_hex_string(uint32_t decimal, char *hexadecimal) {	
	int pos = 9;
	hexadecimal[0] = '0';
	hexadecimal[1] = 'x';
	hexadecimal[10] = '\0';
	while (1) {
		int mod = decimal % 16;
		if (mod < 10) {
			hexadecimal[pos] = 48 + mod;
		} else {
			hexadecimal[pos] = 65 + (mod - 10);
		}
		decimal = decimal / 16;
		pos--;

		if (decimal == 0) {
			if (pos > 1) {
				for (int i = 2; i <= pos; i++) {
					hexadecimal[i] = '0';
				}
			}
			break;
		}
	}
	return OK;
}

static int string_to_script(char *string, t_codec_init_script_entry *script) {
	int cnt = 0;

	const char *ptr = string;
	while (*ptr && cnt < SYU645B_REG_DATA_TYPE_MAX) {
		if (*ptr == '0' && (*(ptr + 1) == 'x' || *(ptr + 1) == 'X')) {
			char *end_ptr;
			uint8_t val = strtol(ptr, &end_ptr, 16);

			if (ptr != end_ptr) {
				if (cnt == 0) {
					script->addr = val;
				} else {
					script->val[cnt-1] = val;	
				}
				ptr = end_ptr;
				cnt++;
				continue;
			}
		}
		ptr++;
	}

	script->delay = 0;
	script->type = cnt;

	return OK;
}

static int syu645b_set_basic_equalizer(FAR struct syu645b_dev_s *priv, bool set_volume) {
	int ret = syu645b_exec_i2c_script(priv, t_codec_dq_preset_default_script, sizeof(t_codec_dq_preset_default_script) / sizeof(t_codec_init_script_entry));
	if (set_volume) {
		priv->max_volume = 0x9F;
		for (uint8_t i = 0; i < SYU645B_NMIXER_GAIN_COEFF; i++) {
			priv->mixer_gain[i] = 0x1B;
		}
	}
	
	/* And then setVolume Again */
	if (!priv->mute) {
		syu645b_setvolume(priv);
	}
}

static int syu645b_set_equalizer(FAR struct syu645b_dev_s *priv, uint32_t preset)
{
	/* Reset First */
	syu645b_reset_config(priv);

	/* Initialize for i2c write */
	uint8_t reg[SYU645B_REG_DATA_TYPE_MAX];
	FAR struct i2c_dev_s *dev = priv->i2c;
	FAR struct i2c_config_s *syu645b_i2c_config = &(priv->lower->i2c_config);


	int ret = OK;
	char c_preset[EQUALIZER_PRESET_LEN];

	/* Convert preset hex to string for key & Parse equlizer json to gJSON */
	ret = dec_to_hex_string(preset, c_preset);
	if (ret != OK) {
		auddbg("convert dec2hex error preset : %x, ret : %d\n", preset, ret);
		return -EINVAL;
	}
	ret = parse_equalizer_metadata_json();
	if (ret != OK) {
		syu645b_set_basic_equalizer(priv, true);
		auddbg("parsing json error preset : %x, ret : %d\n", preset, ret);
		return ret;
	}

	/* Executes given script through i2c to configure SYU645B device. */
	cJSON *search = cJSON_GetObjectItemCaseSensitive(gJSON, c_preset);

	/* Not find proper key, execute default script*/
	if (!search){
		syu645b_set_basic_equalizer(priv, true);
		cJSON_Delete(gJSON);
		auddbg("search error preset : %x\n", preset);
		return -EINVAL;
	}

	/* Find proper key */
	cJSON *key;
	t_codec_init_script_entry script;
	
	cJSON_ArrayForEach(key, search) {
		if (strcmp(key->string, "_comment") == 0) {
			continue;
		}
		string_to_script(key->valuestring, &script);

		if (script.addr == 0x08 && script.type == SYU645B_REG_D_2BYTE) {
			priv->max_volume = script.val[0];
		}
		if (script.addr == 0x5F && script.type == SYU645B_REG_D_5BYTE) {
			for (uint8_t i = 0; i < SYU645B_NMIXER_GAIN_COEFF; i++) {
				// ToDo: Handle channel polarity in future. By default, it is 0. (script.val[i] & 0x3F) needs to be done.
				priv->mixer_gain[i] = script.val[i];
			}
		}
		reg[0] = script.addr;
		for (int i = 0; i < script.type - 1; i++) {
			reg[i+1] = script.val[i];
		}
		/* TODO rtl8730 returns result of i2c_write wrongly this need to be checked */
		ret = i2c_write(dev, syu645b_i2c_config, (uint8_t *)reg, script.type);
		audvdbg("ret : %d\n", ret);
		if (ret != script.type) {
			/* ETIMEDOUT can be happened if very high thread run simultaneously hence add retry */
			if ((ret == -ETIMEDOUT) || (ret == -EAGAIN)) {
				int count = 0;
				while (count < 5) {
					ret = i2c_write(dev, syu645b_i2c_config, (uint8_t *)reg, script.type);
					if (ret == script.type) {
						break;
					}
					count++;
				}
				if (ret != script.type) {
					auddbg("Error, retry failed for reg addr 0x%x, ret = %d\n", script.addr, ret);
					break;
				}
			} else {
				auddbg("Error, cannot write to reg addr 0x%x, ret = %d\n", script.addr, ret);
				break;
			}
		}
	}
	
	/* And then setVolume Again */
	if (!priv->mute) {
		syu645b_setvolume(priv);
	}
	cJSON_Delete(gJSON);
	return ret;
}

/****************************************************************************
 * Public Functions
 ****************************************************************************/

#ifdef CONFIG_PM
/****************************************************************************
 * Name: syu645b_pm_notify
 *
 * Description:
 *   Notify the driver of new power state. This callback is called after
 *   all drivers have had the opportunity to prepare for the new power state.
 *
 ****************************************************************************/

static void syu645b_pm_notify(struct pm_callback_s *cb, enum pm_state_e state)
{
	/* Currently PM follows the state changes as follows,
	 * On boot, we are in PM_NORMAL. After that we only use PM_NORMAL and PM_SLEEP
	 * on boot : PM_NORMAL -> PM_SLEEP, from there on
	 * PM_SLEEP -> PM_NORMAL -> PM_SLEEP -> PM_NORMAL........
	 */
	audvdbg("pmstate : %d\n", state);
#if 0
	struct syu645b_lower_s *lower = g_syu645b->lower;
#endif
	switch (state) {
	case(PM_SLEEP): {
#if 0
		if (lower->control_hw_reset) {
			lower->control_hw_reset(true);
			up_mdelay(100);
			lower->control_hw_reset(false);
			up_mdelay(100);
		}
#endif
		/* To prevent consume 12v, shutdown */
		syu645b_pwm_shutdown(g_syu645b, true);
	}
	break;
	case(PM_NORMAL): {
		/* Do Nothing */
	} 
	break;
	default: {
		/* Nothing to do */
		audvdbg("default case\n");
	}
	break;
	}
}

/****************************************************************************
 * Name: syu645b_pm_prepare
 *
 * Description:
 *   Request the driver to prepare for a new power state. This is a warning
 *   that the system is about to enter into a new power state. The driver
 *   should begin whatever operations that may be required to enter power
 *   state. The driver may abort the state change mode by returning a
 *   non-zero value from the callback function.
 *
 ****************************************************************************/

static int syu645b_pm_prepare(struct pm_callback_s *cb, enum pm_state_e state)
{
	audvdbg("pmstate : %d\n", state);
	return OK;
}
#endif	/* End of CONFIG_PM */

/****************************************************************************
 * Name: syu645b_initialize
 *
 * Description:
 *   Initialize the SYU645B device.
 *
 * Input Parameters:
 *   i2c     - An I2C driver instance
 *   i2s     - An I2S driver instance
 *   lower   - Persistent board configuration data
 *
 * Returned Value:
 *   A new lower half audio interface for the SYU645B device is returned on
 *   success; NULL is returned on failure.
 *
 ****************************************************************************/
FAR struct audio_lowerhalf_s *syu645b_initialize(FAR struct i2c_dev_s *i2c, FAR struct i2s_dev_s *i2s, FAR struct syu645b_lower_s *lower)
{

	FAR struct syu645b_dev_s *priv;
	/* Sanity check */
	DEBUGASSERT(i2c && lower && i2s);

	audvdbg("I2s dev addr is 0x%x\n", i2s);

	/* Allocate a SYU645B device structure */
	priv = (FAR struct syu645b_dev_s *)kmm_zalloc(sizeof(struct syu645b_dev_s));

	if (!priv) {
		return NULL;
	}

	/* Initialize the SYU645B device structure.  Since we used kmm_zalloc,
	 * only the non-zero elements of the structure need to be initialized.
	 */
	priv->dev.ops = &g_audioops;
	priv->lower = lower;
	priv->i2c = i2c;
	priv->i2s = i2s;

	sem_init(&priv->devsem, 0, 1);

	/* Software reset.  This puts all SYU645B registers back in their
	 * default state.
	 */

	/*reconfigure the SYU645B hardware */
	syu645b_reset_config(priv);

#ifndef CONFIG_AUDIO_EXCLUDE_VOLUME
	priv->max_volume = 0x9F;
	priv->volume = 79;
	priv->min_mixer_gain = 0x00;
	priv->max_mixer_gain = 0x3F;

	/* When syu645b initilize, can not use cjson. So, call syu645b_set_basic_equalizer() instead of syu645b_set_equalizer() */
	syu645b_reset_config(priv);
	syu645b_set_basic_equalizer(priv, true);
	/* Shutdown pwm and then set mute */
	syu645b_pwm_shutdown(priv, true);
	syu645b_setmute(priv, true);
#endif

#ifdef CONFIG_PM
	/* only used during pm callbacks */
	g_syu645b = priv;

	int ret = pm_register(&g_pm_syu645b_cb);
	DEBUGASSERT(ret == OK);
#endif

	return &priv->dev;
}


/** mbed Microcontroller Library
  ******************************************************************************
  * @file    spi_api.c
  * @author
  * @version V1.0.0
  * @date    2016-08-01
  * @brief   This file provides mbed API for SPI.
  ******************************************************************************
  * @attention
  *
  * This module is a confidential and proprietary property of RealTek and
  * possession or use of this module requires written permission of RealTek.
  *
  * Copyright(c) 2016, Realtek Semiconductor Corporation. All rights reserved.
  ******************************************************************************
  */
#include "objects.h"
#include "spi_api.h"
#include "spi_ex_api.h"
#include "PinNames.h"
#define CONFIG_GDMA_EN 1

static const char *const TAG = "SPI";

/** @addtogroup Ameba_Mbed_API
  * @{
  */

/** @defgroup MBED_SPI
 *  @brief    MBED_SPI driver modules.
 *  @{
 */

/* Exported constants --------------------------------------------------------*/
/** @defgroup MBED_SPI_Exported_Constants MBED_SPI Exported Constants
  * @{
  */

#define USE_DMA_WRITE_MASTER_READ	1

/** @} */

/** @defgroup MBED_SPI_Exported_Types MBED_SPI Exported Types
  * @{
  */

/** @defgroup MBED_SPI_Structure_Type MBED_SPI Structure Type
  * @{
  */
typedef struct {
	GDMA_InitTypeDef SSITxGdmaInitStruct;
	GDMA_InitTypeDef SSIRxGdmaInitStruct;
	IRQn_Type   IrqNum;
	SPI_TypeDef *spi_dev;

	void (*RxCompCallback)(void *Para);
	void *RxCompCbPara;
	void (*TxCompCallback)(void *Para);
	void *TxCompCbPara;
	void (*TxIdleCallback)(void *Para);
	void *TxIdleCbPara;

	void *RxData;
	void *TxData;
	u32  RxLength;
	u32  TxLength;

	u32   Index;
	u32   Role;

	/* mbed var */
	volatile u32 dma_en;

	u32 is_readwrite;
} HAL_SSI_ADAPTOR, *PHAL_SSI_ADAPTOR;


/**
  * @}
  */

/** @defgroup MBED_SPI_Exported_Constants MBED_SPI Exported Constants
  * @{
  */

static HAL_SSI_ADAPTOR ssi_adapter_g[2];

/** @} */

/** @defgroup MBED_SPI_Exported_Functions MBED_SPI Exported Functions
  * @{
  */
void spi_flush_rx_fifo(spi_t *obj);

static void spi_tx_done_callback(void *spi_obj)
{
	spi_t *obj = (spi_t *)spi_obj;
	spi_irq_handler handler;

	if (obj->state & SPI_STATE_TX_BUSY) {
		obj->state &= ~SPI_STATE_TX_BUSY;
		if (obj->irq_handler) {
			handler = (spi_irq_handler)obj->irq_handler;
			handler(obj->irq_id, SpiTxIrq);
		}
	}
}

static void spi_rx_done_callback(void *spi_obj)
{
	spi_t *obj = (spi_t *)spi_obj;
	spi_irq_handler handler;

	obj->state &= ~SPI_STATE_RX_BUSY;
	if (obj->irq_handler) {
		handler = (spi_irq_handler)obj->irq_handler;
		handler(obj->irq_id, SpiRxIrq);
	}
}

// Bus Idle: Real TX done, TX FIFO empty and bus shift all data out already
void spi_bus_tx_done_callback(void *spi_obj)
{
	spi_t *obj = (spi_t *)spi_obj;
	spi_irq_handler handler;

	if (obj->bus_tx_done_handler) {
		handler = (spi_irq_handler)obj->bus_tx_done_handler;
		handler(obj->bus_tx_done_irq_id, SpiTxIrq);
	}
}

/**
  * @brief  Register SPI bus Tx done interrupt handler if needed.
  * @param  obj: SPI object defined in application software.
  * @param  handler: Interrupt bus Tx done callback function.
  * @param  id: Interrupt bus Tx done callback parameter.
  * @retval none
  */
void spi_bus_tx_done_irq_hook(spi_t *obj, spi_irq_handler handler, uint32_t id)
{
	obj->bus_tx_done_handler = (u32)handler;
	obj->bus_tx_done_irq_id = (u32)id;
}

static u32 ssi_interrupt(void *Adaptor)
{
	PHAL_SSI_ADAPTOR ssi_adapter = (PHAL_SSI_ADAPTOR) Adaptor;
	u32 InterruptStatus = SSI_GetIsr(ssi_adapter->spi_dev);
	u32 DataFrameSize = SSI_GetDataFrameSize(ssi_adapter->spi_dev);

	SSI_SetIsrClean(ssi_adapter->spi_dev, InterruptStatus);

	if (InterruptStatus & (SPI_BIT_TXOIS | SPI_BIT_RXUIS | SPI_BIT_RXOIS | SPI_BIT_MSTIS_FAEIS)) {
		RTK_LOGI(TAG, "[INT] Tx/Rx Warning %lx \n", InterruptStatus);
	}

	if ((InterruptStatus & SPI_BIT_RXFIS)) {
		u32 TransLen = 0;

		TransLen = SSI_ReceiveData(ssi_adapter->spi_dev, ssi_adapter->RxData, ssi_adapter->RxLength);
		ssi_adapter->RxLength -= TransLen;
		if (DataFrameSize > 8) {
			// 16~9 bits mode
			ssi_adapter->RxData = (void *)(((u16 *)ssi_adapter->RxData) + TransLen);
		} else {
			// 8~4 bits mode
			ssi_adapter->RxData = (void *)(((u8 *)ssi_adapter->RxData) + TransLen);
		}

		if (ssi_adapter->RxLength == 0) {
			SSI_INTConfig(ssi_adapter->spi_dev, (SPI_BIT_RXFIM | SPI_BIT_RXOIM | SPI_BIT_RXUIM), DISABLE);
			if (ssi_adapter->RxCompCallback != NULL) {
				ssi_adapter->RxCompCallback(ssi_adapter->RxCompCbPara);
			}
		}
	}

	if (InterruptStatus & SPI_BIT_TXEIS) {
		u32 TransLen = 0;
		volatile u32 bus_busy;
		u32 i;

		/* all data complete */
		if (ssi_adapter->TxLength == 0) {
			SSI_INTConfig(ssi_adapter->spi_dev, (SPI_BIT_TXOIM | SPI_BIT_TXEIM), DISABLE);
			for (i = 0; i < 1000000; i++) {
				bus_busy = SSI_Busy(ssi_adapter->spi_dev);
				if (!bus_busy) {
					break;  // break the for loop
				}
			}

			// If it's not a dummy TX for master read SPI, then call the TX_done callback
			if (ssi_adapter->TxData != NULL) {
				if (ssi_adapter->TxIdleCallback != NULL) {
					ssi_adapter->TxIdleCallback(ssi_adapter->TxIdleCbPara);
				}
			}

			return 0;
		}

		TransLen = SSI_SendData(ssi_adapter->spi_dev, ssi_adapter->TxData,
								ssi_adapter->TxLength, ssi_adapter->Role);

		ssi_adapter->TxLength -= TransLen;
		if (ssi_adapter->TxData != NULL) {
			if (DataFrameSize > 8) {
				// 16~9 bits mode
				ssi_adapter->TxData = (void *)(((u16 *)ssi_adapter->TxData) + TransLen);
			} else {
				// 8~4 bits mode
				ssi_adapter->TxData = (void *)(((u8 *)ssi_adapter->TxData) + TransLen);
			}
		}
		/* all data write into fifo */
		if (ssi_adapter->TxLength == 0) {
			SSI_INTConfig(ssi_adapter->spi_dev, (SPI_BIT_TXOIM), DISABLE);
			// If it's not a dummy TX for master read SPI, then call the TX_done callback
			if (ssi_adapter->TxData != NULL) {
				if (ssi_adapter->TxCompCallback != NULL) {
					ssi_adapter->TxCompCallback(ssi_adapter->TxCompCbPara);
				}
			}
		}
	}

	return 0;
}

static u32 ssi_int_read(void *Adapter, void *RxData, u32 Length)
{
	PHAL_SSI_ADAPTOR ssi_adapter = (PHAL_SSI_ADAPTOR) Adapter;
	u32 DataFrameSize = SSI_GetDataFrameSize(ssi_adapter->spi_dev);

	assert_param(Length != 0);

	/*  As a Slave mode, if the peer(Master) side is power off, the BUSY flag is always on */
	if (SSI_Busy(ssi_adapter->spi_dev)) {
		RTK_LOGW(TAG, "ssi_int_read: SSI is busy\n");
		return FALSE;
	}

	if (DataFrameSize > 8) {
		/*  16~9 bits mode */
		ssi_adapter->RxLength = Length >> 1; // 2 bytes(16 bit) every transfer
	} else {
		/*  8~4 bits mode */
		ssi_adapter->RxLength = Length; // 1 byte(8 bit) every transfer
	}

	ssi_adapter->RxData = RxData;

	SSI_INTConfig(ssi_adapter->spi_dev, (SPI_BIT_RXFIM | SPI_BIT_RXOIM | SPI_BIT_RXUIM), ENABLE);

	return TRUE;
}

static u32 ssi_int_write(void *Adapter, u8 *pTxData, u32 Length)
{
	PHAL_SSI_ADAPTOR ssi_adapter = (PHAL_SSI_ADAPTOR) Adapter;
	u32 DataFrameSize = SSI_GetDataFrameSize(ssi_adapter->spi_dev);

	assert_param(Length != 0);

	if (DataFrameSize > 8) {
		/*  16~9 bits mode */
		ssi_adapter->TxLength = Length >> 1; // 2 bytes(16 bit) every transfer
	} else {
		/*  8~4 bits mode */
		ssi_adapter->TxLength = Length; // 1 byte(8 bit) every transfer
	}

	ssi_adapter->TxData = (void *)pTxData;
	SSI_INTConfig(ssi_adapter->spi_dev, (SPI_BIT_TXOIM | SPI_BIT_TXEIM), ENABLE);

	return TRUE;
}

/* GDMA IRQ Handler */
static u32 ssi_dma_tx_irq(void *Data)
{
	PHAL_SSI_ADAPTOR ssi_adapter = (PHAL_SSI_ADAPTOR) Data;
	PGDMA_InitTypeDef GDMA_InitStruct;

	GDMA_InitStruct = &ssi_adapter->SSITxGdmaInitStruct;

	/* Clear Pending ISR */
	GDMA_ClearINT(GDMA_InitStruct->GDMA_Index, GDMA_InitStruct->GDMA_ChNum);
	GDMA_Cmd(GDMA_InitStruct->GDMA_Index, GDMA_InitStruct->GDMA_ChNum, DISABLE);

	SSI_SetDmaEnable(ssi_adapter->spi_dev, DISABLE, SPI_BIT_TDMAE);
	/* we should only free the channel during spi_free */
	// GDMA_ChnlFree(GDMA_InitStruct->GDMA_Index, GDMA_InitStruct->GDMA_ChNum);

	/* Clear dma_en BEFORE the completion callback: the callback chain ends in
	 * sem_post(&priv->txsem), which can wake the waiting task on the other
	 * core immediately. If that task issues the next chunk's DMA before this
	 * flag is cleared, ssi_dma_send() sees a stale TX_EN bit, silently drops
	 * the new issue, and the caller blocks forever waiting for a completion
	 * that will never come
	 *
	 */
	__atomic_fetch_and(&ssi_adapter->dma_en, ~SPI_DMA_TX_EN, __ATOMIC_SEQ_CST);

	/*  Call user TX complete callback */
	if (NULL != ssi_adapter->TxCompCallback && ssi_adapter->is_readwrite) {
		ssi_adapter->TxCompCallback(ssi_adapter->TxCompCbPara);
	}

	return 0;
}

static u32 ssi_dma_rx_irq(void *Data)
{
	PHAL_SSI_ADAPTOR ssi_adapter = (PHAL_SSI_ADAPTOR) Data;
	u32 Length = ssi_adapter->RxLength;
	u32 *pRxData = ssi_adapter->RxData;
	PGDMA_InitTypeDef GDMA_InitStruct;

	GDMA_InitStruct = &ssi_adapter->SSIRxGdmaInitStruct;

	/* Clear Pending ISR */
	GDMA_ClearINT(GDMA_InitStruct->GDMA_Index, GDMA_InitStruct->GDMA_ChNum);
	GDMA_Cmd(GDMA_InitStruct->GDMA_Index, GDMA_InitStruct->GDMA_ChNum, DISABLE);

	DCache_Invalidate((u32) pRxData, Length);

	/* Set SSI DMA Disable */
	SSI_SetDmaEnable(ssi_adapter->spi_dev, DISABLE, SPI_BIT_RDMAE);

	/* we should only free the channel during spi_free */
	// GDMA_ChnlFree(GDMA_InitStruct->GDMA_Index, GDMA_InitStruct->GDMA_ChNum);

	/* Clear dma_en BEFORE the completion callback: the callback chain ends in
	 * sem_post(&priv->rxsem), which can wake the waiting task on the other
	 * core immediately. If that task issues the next chunk's DMA before this
	 * flag is cleared, ssi_dma_recv() sees a stale RX_EN bit, silently drops
	 * the new issue, and the caller blocks forever waiting for a completion
	 * that will never come.
	 */
	__atomic_fetch_and(&ssi_adapter->dma_en, ~SPI_DMA_RX_EN, __ATOMIC_SEQ_CST);

	/*  Call user RX complete callback */
	if (NULL != ssi_adapter->RxCompCallback) {
		ssi_adapter->RxCompCallback(ssi_adapter->RxCompCbPara);
	}

	return 0;
}

static u32 ssi_dma_send(void *Adapter, u8 *pTxData, u32 Length)
{
	PHAL_SSI_ADAPTOR ssi_adapter = (PHAL_SSI_ADAPTOR) Adapter;
	u32 ret = TRUE;
	u32 prev_dma_en;

	assert_param(Length != 0);
	assert_param(pTxData != NULL);

	/* __atomic_fetch_or() sets the bit AND
	 * returns the value from just before the OR was applied, in one
	 * indivisible step - so checking that returned value tells us,
	 * race-free, whether WE are the one who just transitioned the bit from
	 * 0 to 1 (prev_dma_en's bit clear) or whether it was already 1 (someone
	 * else's transfer still in flight). Setting a bit that's already 1 is a
	 * harmless no-op, so there's no cleanup needed on the "already set"
	 * path.
	 */
	prev_dma_en = __atomic_fetch_or(&ssi_adapter->dma_en, SPI_DMA_TX_EN, __ATOMIC_SEQ_CST);
	if (prev_dma_en & SPI_DMA_TX_EN) {
		return FALSE;
	}

	ssi_adapter->TxLength = Length;
	ssi_adapter->TxData = (void *)pTxData;

	SSI_SetDmaEnable(ssi_adapter->spi_dev, ENABLE, SPI_BIT_TDMAE);

	ret = SSI_TXGDMA_Init(ssi_adapter->Index, &ssi_adapter->SSITxGdmaInitStruct,
						  ssi_adapter, (IRQ_FUN) ssi_dma_tx_irq,
						  pTxData, Length);

	//NVIC_SetPriority(GDMA_GetIrqNum(0, ssi_adapter->SSITxGdmaInitStruct.GDMA_ChNum), 10);

	return ret;
}

static u32 ssi_dma_recv(void *Adapter, u8  *pRxData, u32 Length)
{
	PHAL_SSI_ADAPTOR ssi_adapter = (PHAL_SSI_ADAPTOR) Adapter;
	u32 ret = TRUE;
	u32 prev_dma_en;

	assert_param(Length != 0);
	assert_param(pRxData != NULL);

	prev_dma_en = __atomic_fetch_or(&ssi_adapter->dma_en, SPI_DMA_RX_EN, __ATOMIC_SEQ_CST);
	if (prev_dma_en & SPI_DMA_RX_EN) {
		return FALSE;
	}


	ssi_adapter->RxLength = Length;
	ssi_adapter->RxData = (void *)pRxData;

	ret = SSI_RXGDMA_Init(ssi_adapter->Index, &ssi_adapter->SSIRxGdmaInitStruct,
						  ssi_adapter, (IRQ_FUN) ssi_dma_rx_irq,
						  pRxData, Length);

	//NVIC_SetPriority(GDMA_GetIrqNum(0, ssi_adapter->SSIRxGdmaInitStruct.GDMA_ChNum), 11);

	/* Set SSI DMA Enable */
	SSI_SetDmaEnable(ssi_adapter->spi_dev, ENABLE, SPI_BIT_RDMAE);

	return ret;
}

static u32 spi_stop_recv(spi_t *obj)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];
	PGDMA_InitTypeDef GDMA_InitStruct = &ssi_adapter->SSIRxGdmaInitStruct;
	u32 DMAStopAddr = 0;
	u32 ReceivedCnt;
	u8 DmaMode = 0;

	SSI_INTConfig(ssi_adapter->spi_dev, (SPI_BIT_RXFIM | SPI_BIT_RXOIM | SPI_BIT_RXUIM), DISABLE);

	DmaMode = (__atomic_load_n(&ssi_adapter->dma_en, __ATOMIC_SEQ_CST) & SPI_DMA_RX_EN) ? 1 : 0;

	if (DmaMode) {
		/* Set SSI DMA Disable */
		SSI_SetDmaEnable(ssi_adapter->spi_dev, DISABLE, SPI_BIT_RDMAE);

		/* Clear Pending ISR */
		GDMA_ClearINT(GDMA_InitStruct->GDMA_Index, GDMA_InitStruct->GDMA_ChNum);
		GDMA_ChCleanAutoReload(GDMA_InitStruct->GDMA_Index, GDMA_InitStruct->GDMA_ChNum, CLEAN_RELOAD_SRC_DST);
		GDMA_Cmd(GDMA_InitStruct->GDMA_Index, GDMA_InitStruct->GDMA_ChNum, DISABLE);
		DMAStopAddr = GDMA_GetDstAddr(GDMA_InitStruct->GDMA_Index, GDMA_InitStruct->GDMA_ChNum);
		GDMA_ChnlFree(GDMA_InitStruct->GDMA_Index, GDMA_InitStruct->GDMA_ChNum);

		ReceivedCnt = DMAStopAddr - (u32)(ssi_adapter->RxData);
		ssi_adapter->RxLength -= ReceivedCnt;
		ssi_adapter->RxData = (u8 *)(ssi_adapter->RxData) + ReceivedCnt;

		__atomic_fetch_and(&ssi_adapter->dma_en, ~SPI_DMA_RX_EN, __ATOMIC_SEQ_CST);
	}

	if (ssi_adapter->RxLength > 0) {
		ReceivedCnt = SSI_ReceiveData(ssi_adapter->spi_dev, ssi_adapter->RxData, ssi_adapter->RxLength);
		if (DmaMode && (SSI_GetDataFrameSize(ssi_adapter->spi_dev) > 8)) {
			ReceivedCnt = ReceivedCnt * 2;
		}
		ssi_adapter->RxLength -= ReceivedCnt;
	}

	if (ssi_adapter->RxLength == 0) {
		spi_flush_rx_fifo(obj);
	}

	obj->state &= ~ SPI_STATE_RX_BUSY;

	return HAL_OK;
}

/**
  * @brief  Initialize the SPI device, including clock, function, interrupt and SPI registers.
  * @param  obj: SPI object defined in application software.
  * @param  mosi: MOSI PinName according to pinmux spec.
  * @param  miso: MISO PinName according to pinmux spec.
  * @param  sclk: SCLK PinName according to pinmux spec.
  * @param  ssel: CS PinName according to pinmux spec.
  * @retval none
  * @attention Remember to set obj->spi_index to MBED_SPI0 or MBED_SPI1 before calling spi_init.
  */
void spi_init(spi_t *obj, PinName mosi, PinName miso, PinName sclk, PinName ssel)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];
	SSI_InitTypeDef SSI_InitStruct;

	if ((obj->spi_idx != MBED_SPI0) && (obj->spi_idx != MBED_SPI1)) {
		RTK_LOGE(TAG, "spi_init: you should set spi_idx MBED_SPI0 or MBED_SPI1");
		assert_param(0);
	}

	ssi_adapter->Index = spi_idx;
	ssi_adapter->spi_dev = SPI_DEV_TABLE[ssi_adapter->Index].SPIx;
	obj->sclk = (u8)sclk;

	if (spi_idx == 1) {
		RCC_PeriphClockCmd(APBPeriph_SPI1, APBPeriph_SPI1_CLOCK, ENABLE);

	} else {
		RCC_PeriphClockCmd(APBPeriph_SPI0, APBPeriph_SPI0_CLOCK, ENABLE);
	}
	Pinmux_Config(mosi, PINMUX_FUNCTION_SPI);
	Pinmux_Config(miso, PINMUX_FUNCTION_SPI);
	Pinmux_Config(sclk, PINMUX_FUNCTION_SPI);
	Pinmux_Config(ssel, PINMUX_FUNCTION_SPI);

	SSI_StructInit(&SSI_InitStruct);
	SSI_Init(ssi_adapter->spi_dev, &SSI_InitStruct);

	ssi_adapter->IrqNum = SPI_DEV_TABLE[ssi_adapter->Index].IrqNum;
	InterruptRegister((IRQ_FUN)ssi_interrupt, ssi_adapter->IrqNum, (u32)ssi_adapter, 5);
	InterruptEn(ssi_adapter->IrqNum, 5);

	ssi_adapter->TxCompCallback = spi_tx_done_callback;
	ssi_adapter->TxCompCbPara = (void *)obj;
	ssi_adapter->RxCompCallback = spi_rx_done_callback;
	ssi_adapter->RxCompCbPara = (void *)obj;
	ssi_adapter->TxIdleCallback = spi_bus_tx_done_callback;
	ssi_adapter->TxIdleCbPara = (void *)obj;
	obj->state = SPI_STATE_READY;

#ifdef CONFIG_GDMA_EN
	ssi_adapter->dma_en = 0;
#endif
}

/**
  * @brief  Deinitialize and Disable the SPI device, include interrupt/DMA/DISABLE SPI.
  * @param  obj: SPI object defined in application software.
  * @retval none
  */
void spi_free(spi_t *obj)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];

	InterruptDis(ssi_adapter->IrqNum);
	InterruptUnRegister(ssi_adapter->IrqNum);

	SSI_INTConfig(ssi_adapter->spi_dev, (SPI_BIT_RXFIM | SPI_BIT_RXOIM | SPI_BIT_RXUIM), DISABLE);

	PGDMA_InitTypeDef GDMA_InitStruct;
	/* RX case */
	if (ssi_adapter->dma_en & SPI_DMA_RX_EN) {
		GDMA_InitStruct = &ssi_adapter->SSIRxGdmaInitStruct;

		/* Set SSI DMA Disable */
		SSI_SetDmaEnable(ssi_adapter->spi_dev, DISABLE, SPI_BIT_RDMAE);
	}
	/* TX case */
	else {
		GDMA_InitStruct = &ssi_adapter->SSITxGdmaInitStruct;

		/* Set SSI DMA Disable */
		SSI_SetDmaEnable(ssi_adapter->spi_dev, DISABLE, SPI_BIT_TDMAE);
	}
	/* Clear Pending ISR */
	GDMA_ClearINT(GDMA_InitStruct->GDMA_Index, GDMA_InitStruct->GDMA_ChNum);
	GDMA_ChCleanAutoReload(GDMA_InitStruct->GDMA_Index, GDMA_InitStruct->GDMA_ChNum, CLEAN_RELOAD_SRC_DST);
	GDMA_Cmd(GDMA_InitStruct->GDMA_Index, GDMA_InitStruct->GDMA_ChNum, DISABLE);
	GDMA_ChnlFree(GDMA_InitStruct->GDMA_Index, GDMA_InitStruct->GDMA_ChNum);

	obj->state = 0;

	SSI_Cmd(ssi_adapter->spi_dev, DISABLE);
}

/**
  * @brief  Set SPI format, including DFS, Phase, Polarity and Role.
  * @param  obj: SPI object defined in application software.
  * @param  bits: Data frame size, which can be 4~16.
  * @param  mode: This parameter can be one of the following values:
  *		@arg 0: [Polarity,Phase]=[0,0].
  *		@arg 1: [Polarity,Phase]=[0,1].
  *		@arg 2: [Polarity,Phase]=[1,0].
  *		@arg 3: [Polarity,Phase]=[1,1].
  * @param  slave: This parameter can be one of the following values:
  *		@arg 0: Configure SPI as the master.
  *		@arg 1: Configure SPI as the slave.
  * @retval none
  */
void spi_format(spi_t *obj, int bits, int mode, int slave)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];
	u32   SclkPhase;
	u32   SclkPolarity;
	u32 DataFrameSize = (bits - 1);
	SSI_InitTypeDef SSI_InitStruct;

	/*
	* mode | POL PHA
	* -----+--------
	*   0  |  0   0
	*   1  |  0   1
	*   2  |  1   0
	*   3  |  1   1
	*
	* SCPOL_INACTIVE_IS_LOW  = 0,
	* SCPOL_INACTIVE_IS_HIGH = 1
	*
	* SCPH_TOGGLES_IN_MIDDLE = 0,
	* SCPH_TOGGLES_AT_START  = 1
	*/
	switch (mode) {
	case 0:
		SclkPolarity = SCPOL_INACTIVE_IS_LOW;
		SclkPhase    = SCPH_TOGGLES_IN_MIDDLE;
		break;
	case 1:
		SclkPolarity = SCPOL_INACTIVE_IS_LOW;
		SclkPhase    = SCPH_TOGGLES_AT_START;
		break;
	case 2:
		SclkPolarity = SCPOL_INACTIVE_IS_HIGH;
		SclkPhase    = SCPH_TOGGLES_IN_MIDDLE;
		break;
	case 3:
		SclkPolarity = SCPOL_INACTIVE_IS_HIGH;
		SclkPhase    = SCPH_TOGGLES_AT_START;
		break;
	default:  // same as 3
		SclkPolarity = SCPOL_INACTIVE_IS_HIGH;
		SclkPhase    = SCPH_TOGGLES_AT_START;
		break;
	}

	// Re-init after setting role
	SSI_StructInit(&SSI_InitStruct);
	if (slave == 1) {
		SSI_SetRole(ssi_adapter->spi_dev, SSI_SLAVE);
		ssi_adapter->Role = SSI_SLAVE;
		SSI_InitStruct.SPI_Role = SSI_SLAVE;
	} else {
		SSI_SetRole(ssi_adapter->spi_dev, SSI_MASTER);
		ssi_adapter->Role = SSI_MASTER;
		SSI_InitStruct.SPI_Role = SSI_MASTER;
	}
	SSI_Init(ssi_adapter->spi_dev, &SSI_InitStruct);

	SSI_SetSclkPhase(ssi_adapter->spi_dev, SclkPhase);
	SSI_SetSclkPolarity(ssi_adapter->spi_dev, SclkPolarity);
	SSI_SetDataFrameSize(ssi_adapter->spi_dev, DataFrameSize);

	if (slave == 1) {
		if (SclkPolarity == SCPOL_INACTIVE_IS_LOW) {
			PAD_PullCtrl((u32)obj->sclk, GPIO_PuPd_DOWN);
		} else {
			PAD_PullCtrl((u32)obj->sclk, GPIO_PuPd_UP);
		}
	}
}

static u32 spi_get_ipclk(void)
{
	u32 reg_temp;
	u32 hbus_div, ip_clk;

	/* indirectly get np_pll clock according to CPU_ClkGet() in ameba_rom_patch.c */
	u32 Div, np_pll;
	PLL_TypeDef *pll = (PLL_TypeDef *)PLL_BASE;

	Div = PLL_GET_NPLL_DIVN_SDM(pll->PLL_NPPLL_CTRL1) + 2;
	np_pll = 40000000 * Div;

	/* get hbus_div to calculate hbus_clk, which is equal spi ipclk */
	reg_temp = HAL_READ32(SYSTEM_CTRL_BASE_LP, REG_LSYS_CKD_GRP0);
	hbus_div = LSYS_GET_CKD_HBUS(reg_temp) + 1;
	ip_clk = np_pll / hbus_div;

	// printf("np_pll:%lu hbus_div:%lu ip_clk:%lu \r\n", np_pll, hbus_div, ip_clk);

	return ip_clk;
}

/**
  * @brief  Set SPI baudrate.
  * @param  obj: SPI master object defined in application software.
  * @param  hz: Baudrate for SPI bus in units of Hz.
  * @retval none
  * @attention Baudrate to be set should be less than or equal to half of the SPI IpClk.
  * @note none.
  */
void spi_frequency(spi_t *obj, int hz)
{
	uint8_t spi_idx = obj->spi_idx & 0x01;
	u32 IpClk;
	u32 ClockDivider;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];

	IpClk = spi_get_ipclk();

	/* Adjust SCK Divider to an even number */
	ClockDivider = (u32)(IpClk / hz / 2) * 2;

	if ((IpClk / ClockDivider) > (u32)hz) {
		ClockDivider += 2;
	}

	if (ClockDivider >= 0xFFFF) {
		/* devider is 16 bits */
		ClockDivider = 0xFFFE;
	}

	SSI_SetBaudDiv(ssi_adapter->spi_dev, ClockDivider);
}

void spi_set_sample_delay(spi_t *obj, uint32_t sample_delay)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];
	SSI_SetSampleDelay(ssi_adapter->spi_dev, sample_delay);
}

void spi_slave_select(spi_t *obj, ChipSelect slaveindex)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];

	if (ssi_adapter->Role == SSI_MASTER) {
		SSI_SetSlaveEnable(ssi_adapter->spi_dev, slaveindex);
	} else {
		assert_param(0);
	}
}

static inline void ssi_write(spi_t *obj, int value)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];

	while (!SSI_Writeable(ssi_adapter->spi_dev));
	SSI_WriteData(ssi_adapter->spi_dev, value);
}

#ifdef CONFIG_PLATFORM_TIZENRT_OS
bool ssi_check_fifo(spi_t *obj)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];

	return (SSI_Empty(ssi_adapter->spi_dev));
}
#endif /* CONFIG_PLATFORM_TIZENRT_OS */

static inline int ssi_read(spi_t *obj)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];

	while (!SSI_Readable(ssi_adapter->spi_dev));
	return (int)SSI_ReadData(ssi_adapter->spi_dev);
}

/**
  * @brief  Master SPI sends one frame.
  * @param  obj: SPI master object defined in application software.
  * @param  value: Data to be transmitted.
  * @return Data received from slave SPI.
  */
int spi_master_write(spi_t *obj, int value)
{
	ssi_write(obj, value);
	return ssi_read(obj);
}

/**
  * @brief  Get readable state and busy state of slave SPI.
  * @param  obj: SPI slave object defined in application software.
  * @return Readable and busy state of slave SPI.
  */
int spi_slave_receive(spi_t *obj)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];
	int Readable;
	int Busy;

	Readable = SSI_Readable(ssi_adapter->spi_dev);
	Busy     = (int)SSI_Busy(ssi_adapter->spi_dev);
	return ((Readable && !Busy) ? 1 : 0);
}

/**
  * @brief  Slave SPI receives one frame.
  * @param  obj: SPI slave object defined in application software.
  * @return Data received from master SPI.
  */
int spi_slave_read(spi_t *obj)
{
	return ssi_read(obj);
}

/**
  * @brief  Slave SPI sends one frame.
  * @param  obj: SPI slave object defined in application software.
  * @param  value: Data to be transmitted.
  * @retval none
  */
void spi_slave_write(spi_t *obj, int value)
{
	ssi_write(obj, value);
}

/**
  * @brief  Get SPI busy state.
  * @param  obj: SPI object defined in application software.
  * @return Current busy state.
  */
int spi_busy(spi_t *obj)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];

	return (int)SSI_Busy(ssi_adapter->spi_dev);
}

/**
  * @brief  SPI device to flush Rx FIFO.
  * @param  obj: SPI object defined in application software.
  * @retval  none
  */
void spi_flush_rx_fifo(spi_t *obj)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];
	u32 rx_fifo_level;
	u32 i;

	while (SSI_Readable(ssi_adapter->spi_dev)) {
		rx_fifo_level = SSI_GetRxCount(ssi_adapter->spi_dev);
		for (i = 0; i < rx_fifo_level; i++) {
			(void)SSI_ReadData(ssi_adapter->spi_dev);
		}
	}
}

/**
  * @brief  Slave SPI receives data of target length under interrupt mode.
  * @param  obj: SPI slave object defined in application software.
  * @param  rx_buffer: Buffer to save data read from SPI FIFO.
  * @param  length: Number of data bytes to be read.
  * @return Stream init status.
  * @retval HAL_OK: Success.
  * @retval HAL_BUSY: Error.
  */
int32_t spi_slave_read_stream(spi_t *obj, char *rx_buffer, uint32_t length)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];
	int32_t ret;

	if (obj->state & SPI_STATE_RX_BUSY) {
		RTK_LOGW(TAG, "spis int rx: state(0x%lx) is not ready\r\n",
				 obj->state);
		return HAL_BUSY;
	}

	//RTK_LOGI(TAG, "rx_buffer addr: %X, length: %d\n", rx_buffer, length);
	obj->state |= SPI_STATE_RX_BUSY;
	if ((ret = ssi_int_read(ssi_adapter, rx_buffer, length)) != TRUE) {
		obj->state &= ~SPI_STATE_RX_BUSY;
	}

	return (ret == TRUE) ? HAL_OK : HAL_BUSY;
}

/**
  * @brief  Slave SPI sends data of target length under interrupt mode.
  * @param  obj: SPI slave object defined in application software.
  * @param  tx_buffer: Buffer to be written to Tx FIFO.
  * @param  length: Number of data bytes to be sent.
  * @return Stream init status.
  * @retval HAL_OK: Success.
  * @retval HAL_BUSY: Error.
  */
int32_t spi_slave_write_stream(spi_t *obj, char *tx_buffer, uint32_t length)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];
	int32_t ret;

	if (obj->state & SPI_STATE_TX_BUSY) {
		RTK_LOGW(TAG, "spis int tx: state(0x%lx) is not ready\r\n",
				 obj->state);
		return HAL_BUSY;
	}

	obj->state |= SPI_STATE_TX_BUSY;
	if ((ret = ssi_int_write(ssi_adapter, (u8 *) tx_buffer, length)) != TRUE) {
		obj->state &= ~SPI_STATE_TX_BUSY;
	}
	return (ret == TRUE) ? HAL_OK : HAL_BUSY;
}

/**
  * @brief  Master SPI receives data of target length under interrupt mode.
  * @param  obj: SPI master object defined in application software.
  * @param  rx_buffer: Buffer to save data read from SPI FIFO.
  * @param  length: Number of data bytes to be read.
  * @return Stream init status.
  * @retval HAL_OK: Success.
  * @retval HAL_BUSY: Error.
  */
int32_t spi_master_read_stream(spi_t *obj, char *rx_buffer, uint32_t length)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];

	int32_t ret;

	if (obj->state & SPI_STATE_RX_BUSY) {
		RTK_LOGW(TAG, "spim int rx: state(0x%lx) is not ready\r\n",
				 obj->state);
		return HAL_BUSY;
	}

	// wait bus idle
	while (SSI_Busy(ssi_adapter->spi_dev));

	obj->state |= SPI_STATE_RX_BUSY;
	if ((ret = ssi_int_read(ssi_adapter, rx_buffer, length)) == TRUE) {
		/* as Master mode, it need to push data to TX FIFO to generate clock out
		then the slave can transmit data out */
		// send some dummy data out
		if ((ret = ssi_int_write(ssi_adapter, NULL, length)) != TRUE) {
			obj->state &= ~SPI_STATE_RX_BUSY;
		}
	} else {
		obj->state &= ~SPI_STATE_RX_BUSY;
	}

	return (ret == TRUE) ? HAL_OK : HAL_BUSY;
}

/**
  * @brief  Master SPI sends data of target length under interrupt mode.
  * @param  obj: SPI master object defined in application software.
  * @param  tx_buffer: Buffer to be written to Tx FIFO.
  * @param  length: Number of data bytes to be sent.
  * @return Stream init status.
  * @retval HAL_OK: Success.
  * @retval HAL_BUSY: Error.
  */
int32_t spi_master_write_stream(spi_t *obj, char *tx_buffer, uint32_t length)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];
	int32_t ret;

	if (obj->state & SPI_STATE_TX_BUSY) {
		RTK_LOGW(TAG, "spim int tx: state(0x%lx) is not ready\r\n",
				 obj->state);
		return HAL_BUSY;
	}

	obj->state |= SPI_STATE_TX_BUSY;
	/* as Master mode, sending data will receive data at sametime, so we need to
	drop those received dummy data */
	if ((ret = ssi_int_write(ssi_adapter, (u8 *) tx_buffer, length)) != TRUE) {
		obj->state &= ~SPI_STATE_TX_BUSY;
	}
	return (ret == TRUE) ? HAL_OK : HAL_BUSY;
}

/**
  * @brief  Master SPI sends and receives data of target length under interrupt mode.
  * @param  obj: SPI master object defined in application software.
  * @param  tx_buffer: Buffer to be written to Tx FIFO.
  * @param  rx_buffer: Buffer to save data read from SPI FIFO.
  * @param  length: Number of data bytes to be sent and receive.
  * @return Stream init status.
  * @retval HAL_OK: Success.
  * @retval HAL_BUSY: Error.
  */
int32_t spi_master_write_read_stream(spi_t *obj, char *tx_buffer,
									 char *rx_buffer, uint32_t length)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];
	int32_t ret;

	if (obj->state & (SPI_STATE_RX_BUSY | SPI_STATE_TX_BUSY)) {
		RTK_LOGW(TAG, "spim int trx: state(0x%lx) is not ready\r\n",
				 obj->state);
		return HAL_BUSY;
	}

	// wait bus idle
	while (SSI_Busy(ssi_adapter->spi_dev));

	obj->state |= SPI_STATE_RX_BUSY;
	/* as Master mode, sending data will receive data at sametime */
	if ((ret = ssi_int_read(ssi_adapter, rx_buffer, length)) == TRUE) {
		obj->state |= SPI_STATE_TX_BUSY;
		if ((ret = ssi_int_write(ssi_adapter, (u8 *) tx_buffer, length)) != TRUE) {
			obj->state &= ~(SPI_STATE_RX_BUSY | SPI_STATE_TX_BUSY);
			// Disable RX IRQ
			SSI_INTConfig(ssi_adapter->spi_dev, (SPI_BIT_RXFIM | SPI_BIT_RXOIM | SPI_BIT_RXUIM), DISABLE);
		}
	} else {
		obj->state &= ~(SPI_STATE_RX_BUSY);
	}

	return (ret == TRUE) ? HAL_OK : HAL_BUSY;
}

/**
  * @brief  Register SPI interrupt handler if needed.
  * @param  obj: SPI object defined in application software.
  * @param  handler: SPI Interrupt callback function.
  * @param  id: SPI Interrupt callback parameter.
  * @retval none
  */
void spi_irq_hook(spi_t *obj, spi_irq_handler handler, uint32_t id)
{
	obj->irq_handler = (u32)handler;
	obj->irq_id = (u32)id;
}

/**
  * @brief  Slave SPI receives data of target length under DMA mode.
  * @param  obj: SPI slave object defined in application software.
  * @param  rx_buffer: Buffer to save data read from SPI FIFO.
  * @param  length: Number of data bytes to be read.
  * @return Stream init status.
  * @retval HAL_OK: Success.
  * @retval HAL_BUSY: Error.
  */
int32_t spi_slave_read_stream_dma(spi_t *obj, char *rx_buffer, uint32_t length)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];
	int32_t ret;

	if (obj->state & SPI_STATE_RX_BUSY) {
		RTK_LOGW(TAG, "spim dma rx: state(0x%lx) is not ready\r\n",
				 obj->state);
		return HAL_BUSY;
	}

	obj->state |= SPI_STATE_RX_BUSY;
	ret = ssi_dma_recv(ssi_adapter, (u8 *) rx_buffer, length);
	if (ret != TRUE) {
		obj->state &= ~SPI_STATE_RX_BUSY;
	}
	return (ret == TRUE) ? HAL_OK : HAL_BUSY;
}

/**
  * @brief  Slave SPI sends data of target length under DMA mode.
  * @param  obj: SPI slave object defined in application software.
  * @param  tx_buffer: Buffer to be written to Tx FIFO.
  * @param  length: Number of data bytes to be send.
  * @return Stream init status.
  * @retval HAL_OK: Success.
  * @retval HAL_BUSY: Error.
  */
int32_t spi_slave_write_stream_dma(spi_t *obj, char *tx_buffer, uint32_t length)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];
	int32_t ret;

	if (obj->state & SPI_STATE_TX_BUSY) {
		RTK_LOGW(TAG, "spis dma tx: state(0x%lx) is not ready\r\n",
				 obj->state);
		return HAL_BUSY;
	}

	obj->state |= SPI_STATE_TX_BUSY;
	ret = ssi_dma_send(ssi_adapter, (u8 *) tx_buffer, length);
	if (ret != TRUE) {
		obj->state &= ~SPI_STATE_TX_BUSY;
	}
	return (ret == TRUE) ? HAL_OK : HAL_BUSY;
}

/**
  * @brief  Master SPI receives data of target length under DMA mode.
  * @param  obj: SPI master object defined in application software.
  * @param  rx_buffer: Buffer to save data read from SPI FIFO.
  * @param  length: Number of data bytes to be read.
  * @return Stream init status.
  * @retval HAL_OK: Success.
  * @retval HAL_BUSY: Error.
  * @note DMA or Interrupt mode can be used to TX dummy data
  */
int32_t spi_master_read_stream_dma(spi_t *obj, char *rx_buffer, uint32_t length)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];
	int32_t ret;

	if (obj->state & SPI_STATE_RX_BUSY) {
		RTK_LOGW(TAG, "spim dma rx: state(0x%lx) is not ready\r\n",
				 obj->state);
		return HAL_BUSY;
	}

	obj->state |= SPI_STATE_RX_BUSY;
	ret = ssi_dma_recv(ssi_adapter, (u8 *) rx_buffer, length);
	if (ret != TRUE) {
		obj->state &= ~SPI_STATE_RX_BUSY;
	}

	// for master mode, we need to send data to generate clock out
#ifdef USE_DMA_WRITE_MASTER_READ
	// TX DMA is on already, so use DMA to TX data
	// Make the GDMA to use the rx_buffer too
	ssi_adapter->is_readwrite = 0;

	ret = ssi_dma_send(ssi_adapter, (u8 *) rx_buffer, length);
	if (ret != TRUE) {
		obj->state &= ~SPI_STATE_RX_BUSY;
	}
#else
	// TX DMA isn't enabled, so we just use Interrupt mode to TX dummy data
	if ((ret = ssi_int_write(ssi_adapter, NULL, length)) != TRUE) {
		obj->state &= ~SPI_STATE_RX_BUSY;
	}
#endif
	return (ret == TRUE) ? HAL_OK : HAL_BUSY;
}

/**
  * @brief  Master SPI sends data of target length under DMA mode.
  * @param  obj: SPI master object defined in application software.
  * @param  tx_buffer: Buffer to be written to Tx FIFO.
  * @param  length: Number of data bytes to be sent.
  * @return Stream init status.
  * @retval HAL_OK: Success.
  * @retval HAL_BUSY: Error.
  */
int32_t spi_master_write_stream_dma(spi_t *obj, char *tx_buffer, uint32_t length)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];
	int32_t ret;

	if (obj->state & SPI_STATE_TX_BUSY) {
		RTK_LOGW(TAG, "spim dma tx: state(0x%lx) is not ready\r\n",
				 obj->state);
		return HAL_BUSY;
	}

	obj->state |= SPI_STATE_TX_BUSY;
	ret = ssi_dma_send(ssi_adapter, (u8 *) tx_buffer, length);
	if (ret != TRUE) {
		obj->state &= ~SPI_STATE_TX_BUSY;
	}

	return (ret == TRUE) ? HAL_OK : HAL_BUSY;
}

/**
  * @brief  Master SPI sends and receives data of target length under DMA mode.
  * @param  obj: SPI master object defined in application software.
  * @param  tx_buffer: Buffer to be written to Tx FIFO.
  * @param  rx_buffer: Buffer to save data read from SPI FIFO.
  * @param  length: Number of data bytes to be sent and received.
  * @return Stream init status.
  * @retval HAL_OK: Success.
  * @retval HAL_BUSY: Error.
  */
int32_t spi_master_write_read_stream_dma(spi_t *obj, char *tx_buffer,
		char *rx_buffer, uint32_t length)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];
	int32_t ret;

	if (obj->state & (SPI_STATE_RX_BUSY | SPI_STATE_TX_BUSY)) {
		RTK_LOGW(TAG, "spi_master_write_and_read_stream: state(0x%lx) is not ready\r\n", obj->state);
		return HAL_BUSY;
	}

	obj->state |= SPI_STATE_RX_BUSY;
	ret = ssi_dma_recv(ssi_adapter, (u8 *) rx_buffer, length);
	if (ret != TRUE) {
		obj->state &= ~SPI_STATE_RX_BUSY;
		return HAL_BUSY;
	}

	obj->state |= SPI_STATE_TX_BUSY;
	ssi_adapter->is_readwrite = 1;
	ret = ssi_dma_send(ssi_adapter, (u8 *) tx_buffer, length);
	if (ret != TRUE) {
		obj->state &= ~SPI_STATE_TX_BUSY;
		return HAL_BUSY;
	}

	return HAL_OK;
}

/**
  * @brief  Slave SPI receives data of target length under DMA mode before timeout.
  * @param  obj: SPI slave object defined in application software.
  * @param  rx_buffer: Buffer to save data read from SPI FIFO.
  * @param  length: Number of data bytes to be read.
  * @param  timeout_ms: Timeout waiting time in units of ms.
  * @return Number of already read bytes.
  */
int32_t spi_slave_read_stream_dma_timeout(spi_t *obj, char *rx_buffer, uint32_t length, uint32_t timeout_ms)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];
	int ret, timeout = 0;
	uint32_t StartCount = 0;

	assert_param(timeout_ms > 0);

	if (obj->state & SPI_STATE_RX_BUSY) {
		RTK_LOGW(TAG, "spi_slave_read_stream_dma: state(0x%lx) is not ready\r\n", obj->state);
		return -HAL_BUSY;
	}

	obj->state |= SPI_STATE_RX_BUSY;
	ret = ssi_dma_recv(ssi_adapter, (u8 *) rx_buffer, length);
	if (ret != TRUE) {
		obj->state &= ~SPI_STATE_RX_BUSY;
		return -HAL_BUSY;
	}

	StartCount = SYSTIMER_TickGet();

	while (1) {
		/* complete */
		if ((obj->state & SPI_STATE_RX_BUSY) == 0) {
			break;
		}

		/* time out */
		if (SYSTIMER_GetPassTime(StartCount) > timeout_ms) {
			ret = spi_stop_recv(obj);
			obj->state &= ~ SPI_STATE_RX_BUSY;
			timeout = 1;

			RTK_LOGI(TAG, "Slave is timeout\n");
			break;
		}
	}

	//if (SSI_GetDataFrameSize(SPIx) > 8){
	//	ssi_adapter->RxLength <<= 1;
	//}

	if (timeout) {
		return (length - ssi_adapter->RxLength);
	} else {
		return length;
	}
}

/**
  * @brief  Slave SPI receives data of target length under DMA mode and stops if SPI bus is idle.
  * @param  obj: SPI slave object defined in application software.
  * @param  rx_buffer: Buffer to save data read from SPI FIFO.
  * @param  length: Number of data bytes to be read.
  * @return Number of already read bytes.
  */
int32_t spi_slave_read_stream_dma_terminate(spi_t *obj, char *rx_buffer, uint32_t length)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];
	SPI_TypeDef *SPIx = SPI_DEV_TABLE[spi_idx].SPIx;
	int ret;

	if (obj->state & SPI_STATE_RX_BUSY) {
		RTK_LOGW(TAG, "spi_slave_read_stream_dma: state(0x%lx) is not ready\r\n", obj->state);
		return -HAL_BUSY;
	}

	obj->state |= SPI_STATE_RX_BUSY;
	ret = ssi_dma_recv(ssi_adapter, (u8 *) rx_buffer, length);
	if (ret != TRUE) {
		obj->state &= ~SPI_STATE_RX_BUSY;
		return -HAL_BUSY;
	}

	while (obj->state & SPI_STATE_RX_BUSY) {
		if (SSI_Busy(SPIx) == 0) {
			ret = spi_stop_recv(obj);
			goto EndOfDMACS;
		}
	}

EndOfDMACS:
	if ((obj->state & SPI_STATE_RX_BUSY) != 0) {
		obj->state &= ~ SPI_STATE_RX_BUSY;
	}

	//if (SSI_GetDataFrameSize(SPIx) > 8) {
	//	ssi_adapter->RxLength <<= 1;
	//}

	return (length - ssi_adapter->RxLength);
}

/**
  * @brief  Slave device to flush Tx FIFO.
  * @param  obj: SPI slave object defined in application software.
  * @note  All data will be discarded both in Tx FIFO  and Rx FIFO.
  */
void spi_slave_flush_fifo(spi_t *obj)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	SPI_TypeDef *SPIx = SPI_DEV_TABLE[spi_idx].SPIx;

	SSI_Cmd(SPIx, DISABLE);
	SSI_Cmd(SPIx, ENABLE);

	obj->state &= ~SPI_STATE_TX_BUSY;
}

/**
  * @brief  Slave SPI receives data of target length under interrupt mode monitored before timeout.
  * @param  obj: SPI slave object defined in application software.
  * @param  rx_buffer: Buffer to save data read from SPI FIFO.
  * @param  length: Number of data bytes to be read.
  * @param  timeout_ms: Timeout waiting time in units of ms.
  * @return Number of already read bytes.
  */
int32_t spi_slave_read_stream_timeout(spi_t *obj, char *rx_buffer, uint32_t length, uint32_t timeout_ms)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];
	SPI_TypeDef *SPIx = SPI_DEV_TABLE[spi_idx].SPIx;
	uint32_t timeout = 0;
	uint32_t StartCount = 0;

	assert_param(timeout_ms > 0);

	if (obj->state & SPI_STATE_RX_BUSY) {
		RTK_LOGW(TAG, "spi_slave_read_stream: state(0x%lx) is not ready\r\n", obj->state);
		return -HAL_BUSY;
	}

	obj->state |= SPI_STATE_RX_BUSY;
	if (ssi_int_read(ssi_adapter, rx_buffer, length) != TRUE) {
		obj->state &= ~SPI_STATE_RX_BUSY;
		return -HAL_BUSY;
	}

	StartCount = SYSTIMER_TickGet();
	while (1) {
		/* complete */
		if ((obj->state & SPI_STATE_RX_BUSY) == 0) {
			break;
		}

		/* time out */
		if (SYSTIMER_GetPassTime(StartCount) > timeout_ms) {
			spi_stop_recv(obj);
			obj->state &= ~ SPI_STATE_RX_BUSY;
			timeout = 1;

			RTK_LOGI(TAG, "Slave is timeout\n");
			break;
		}
	}

	if (SSI_GetDataFrameSize(SPIx) > 8) {
		ssi_adapter->RxLength <<= 1;
	}

	if (timeout) {
		return (length - ssi_adapter->RxLength);
	} else {
		return length;
	}
}

/**
  * @brief  Slave SPI receives data of target length under interrupt mode and stops if SPI bus is idle.
  * @param  obj: SPI slave object defined in application software.
  * @param  rx_buffer: Buffer to save data read from SPI FIFO.
  * @param  length: Number of data bytes to be read.
  * @return Number of data bytes already read if success or -HAL_BUSY if error happens.
  */
int32_t spi_slave_read_stream_terminate(spi_t *obj, char *rx_buffer, uint32_t length)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;
	PHAL_SSI_ADAPTOR ssi_adapter = &ssi_adapter_g[spi_idx];
	SPI_TypeDef *SPIx = SPI_DEV_TABLE[spi_idx].SPIx;

	if (obj->state & SPI_STATE_RX_BUSY) {
		RTK_LOGW(TAG, "spi_slave_read_stream_dma: state(0x%lx) is not ready\r\n", obj->state);
		return -HAL_BUSY;
	}

	obj->state |= SPI_STATE_RX_BUSY;
	if (ssi_int_read(ssi_adapter, rx_buffer, length) != TRUE) {
		obj->state &= ~SPI_STATE_RX_BUSY;
		return -HAL_BUSY;
	}

	while (obj->state & SPI_STATE_RX_BUSY) {
		if (SSI_Busy(SPIx) == 0) {
			spi_stop_recv(obj);
			goto EndOfCS;
		}
	}

EndOfCS:
	if ((obj->state & SPI_STATE_RX_BUSY) != 0) {
		obj->state &= ~ SPI_STATE_RX_BUSY;
	}

	if (SSI_GetDataFrameSize(SPIx) > 8) {
		ssi_adapter->RxLength <<= 1;
	}

	return (length - ssi_adapter->RxLength);
}

/**
  * @brief  Enable SPI device clock.
  * @param  obj: SPI object defined in application software.
  * @retval none
  */
void spi_enable(spi_t *obj)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;

	if (spi_idx == 1) {
		RCC_PeriphClockCmd(APBPeriph_SPI1, APBPeriph_SPI1_CLOCK, ENABLE);
	} else {
		RCC_PeriphClockCmd(APBPeriph_SPI0, APBPeriph_SPI0_CLOCK, ENABLE);
	}
}

/**
  * @brief  Disable SPI device clock.
  * @param  obj: SPI object defined in application software.
  * @retval none
  */
void spi_disable(spi_t *obj)
{
	uint8_t  spi_idx = obj->spi_idx & 0x01;

	if (spi_idx == 1) {
		RCC_PeriphClockCmd(APBPeriph_SPI1, APBPeriph_SPI1_CLOCK, DISABLE);
	} else {
		RCC_PeriphClockCmd(APBPeriph_SPI0, APBPeriph_SPI0_CLOCK, DISABLE);
	}
}
/**
  * @}
  */

/**
  * @}
  */

/**
  * @}
  */

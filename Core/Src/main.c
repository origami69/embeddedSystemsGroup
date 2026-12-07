/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "dma.h"
#include "spi.h"
#include "gpio.h"
#include "wizchip_conf.h"
#include "w5500.h"
#include <stdint.h>
#include <string.h>
//definitions from wiznet and a couple of my own
#define PORT_COUNT        2U
#define QUEUE_MAX_SIZE    16U
#define HASHMAP_MAX_SIZE  61U
#define MAC_ADDRESS_SIZE  6U
#define MAX_PACKET_SIZE 1518U
// put into queue
typedef struct dmaBuffer {
	 uint16_t packet_length;
	 uint8_t  pad[2];
	 uint8_t  portBuffer[MAX_PACKET_SIZE];
} dmaBuffer;

//put this into hashmap
typedef struct macStruct {
	uint32_t last_seen;
	uint8_t  mac_address[6];
	uint8_t  port;
	uint8_t  isUsed;
} macStruct;
// MAC address cleanup notification
volatile uint8_t theState = 0;
static SPI_HandleTypeDef *const spiPorts[3] = {
    &hspi1,
    &hspi2,
    &hspi3
};
static const uint16_t csPins[3] = {
    GPIO_PIN_7,
    GPIO_PIN_8,
    GPIO_PIN_9
};
enum {
    PORT_IDLE = 0,
    RX_DMA,
    RX_DONE,
    RX_COMMAND,
    TX_DMA,
    TX_DONE,
    TX_COMMAND,
    TX_ETHERNET,
    PORT_ERROR
};
static volatile uint8_t port_state[3] = {0};
static volatile uint8_t rx_requested[3] = {0};
static uint8_t tx_src_port[3] = {0};
static uint8_t forwarding_mask[3] = {0};
static uint16_t packet_pointer[3] = {0};
static uint8_t rxDummy[MAX_PACKET_SIZE] = {0};
static uint8_t active_port = 0;
//hashmap we use a special https://www.isthe.com/chongo/tech/comp/fnv/#FNV-param
static macStruct forwarding[HASHMAP_MAX_SIZE];
uint8_t max = HASHMAP_MAX_SIZE;
uint32_t hashValue(uint8_t* arrs) {
    uint32_t h = 2166136261;
    for(uint8_t i = 0; i < 6; i++){
        h = (h ^ arrs[i]) * 16777619;
    }
    return h % max;
}
macStruct* insert(uint8_t* arrs) {
    uint8_t getPos = hashValue(arrs);
    for(uint8_t j = getPos; j < max;j++) {
        if(forwarding[j].isUsed == 0) {
            return &forwarding[j];
        }
    }
    for(uint8_t j = 0; j < getPos;j++ ) {
        if(forwarding[j].isUsed == 0){
            return &forwarding[j];
        }
    }
    return 0x0;
}
macStruct* get(uint8_t* arrs) {
    uint8_t idx = hashValue(arrs);
    for(uint8_t j = idx; j < max;j++) {
        if(forwarding[j].isUsed != 0 && memcmp(arrs, forwarding[j].mac_address, 6) == 0){
            return &forwarding[j];
        }
    }
    for(uint8_t j = 0; j < idx;j++ ) {
        if(forwarding[j].isUsed != 0 && memcmp(arrs, forwarding[j].mac_address, 6) == 0) {
            return &forwarding[j];
        }
    }
    return 0x0;
}
	static dmaBuffer myList[PORT_COUNT][QUEUE_MAX_SIZE];
	volatile uint8_t fronters[PORT_COUNT] = {0};
    volatile uint8_t backers[PORT_COUNT] = {0};
    const uint8_t capacity = QUEUE_MAX_SIZE;
    uint8_t isFull(uint8_t selector) {
        return ((backers[selector] + 1U) &
                (capacity - 1U)) == fronters[selector];
    }
    uint8_t isEmpty(uint8_t selectors) {
        return fronters[selectors] == backers[selectors];
    }
    uint8_t push_b(uint16_t theLen, uint8_t selector) {
        uint8_t next = (backers[selector] + 1) & (capacity - 1);
        if (next == fronters[selector]) {
            return 0;
        }
        myList[selector][backers[selector]].packet_length = theLen;
    	__DMB();
        backers[selector] = next;
        return 1;
    }
    dmaBuffer* get_h(uint8_t selector) {
        return &myList[selector][fronters[selector]];
    }
    void setFront(uint8_t selector){
    	fronters[selector] = (fronters[selector] + 1) & (capacity - 1);
    }
    dmaBuffer* get_b(uint8_t selector)
    {
        if (isFull(selector)) {
            return 0x0;
        }

        return &myList[selector][backers[selector]];
    }
void SystemClock_Config(void);
void personalConfig(void);
void W5500_ResetAll(void);
void W5500_Setup(void);
void W5500_Init(uint8_t port);
static void wizSelect(void);
static void wizDeselect(void);
static uint8_t wizRead(void);
static void wizWrite(uint8_t data);
uint16_t readLen(uint8_t port);
void startRx(uint8_t port);
void startTx(uint8_t dest, uint8_t src, dmaBuffer *pkt);
void releaseTxBuffer(uint8_t dest);
// this is my actual logic for each port
void processPort(uint8_t port) {
    if (isEmpty(port)) {
        return;
    }
    dmaBuffer *pkt = get_h(port);
    if (forwarding_mask[port] == 0) {
        if (pkt->packet_length < 14U || pkt->packet_length > MAX_PACKET_SIZE) {
            setFront(port);
            return;
        }
        uint8_t *src = &pkt->portBuffer[6];
        uint8_t *dst = &pkt->portBuffer[0];
        if (!(src[0] & 1U)) {
            macStruct *entry = get(src);
            if (entry == 0x0) {
                entry = insert(src);
            }
            if (entry != 0x0) {
                memcpy(entry->mac_address, src, 6);
                entry->port = port;
                entry->last_seen = TIM5->CNT;
                entry->isUsed = 1;
            }
        }
        macStruct *forwardTo = 0x0;
        if (!(dst[0] & 1U)) {
            forwardTo = get(dst);
        }
        if (forwardTo == 0x0) {
            forwarding_mask[port] = ((1U << PORT_COUNT) - 1U) & ~(1U << port);
        } else if (forwardTo->port == port) {
            setFront(port);
            return;
        } else {
            forwarding_mask[port] = 1U << forwardTo->port;
        }
    }
    for (uint8_t dest = 0; dest < PORT_COUNT; dest++) {
    	 if (forwarding_mask[port] & (1U << dest)) {
    	        startTx(dest, port, pkt);
    	 }
    }
}
void servicePort(uint8_t port) {
    active_port = port;
    switch (port_state[port]) {
        case PORT_IDLE:
        case RX_DMA:
        case TX_DMA:
            break;
        case RX_DONE: {
            wizDeselect();
            dmaBuffer *pkt = get_b(port);
            setSn_RX_RD(0,
                (uint16_t)(packet_pointer[port] +
                pkt->packet_length + 2U));
            setSn_CR(0, Sn_CR_RECV);
            port_state[port] = RX_COMMAND;
            break;
        }

        case RX_COMMAND: {
            if (getSn_CR(0) != 0) {
                break;
            }
            dmaBuffer *pkt = get_b(port);
            push_b(pkt->packet_length, port);
            rx_requested[port] = 1;
            port_state[port] = PORT_IDLE;
            break;
        }

        case TX_DONE: {
            wizDeselect();
            dmaBuffer *pkt = get_h(tx_src_port[port]);
            setSn_TX_WR(0,
                (uint16_t)(packet_pointer[port] +
                pkt->packet_length));
            setSn_CR(0, Sn_CR_SEND);
            port_state[port] = TX_COMMAND;
            break;
        }
        case TX_COMMAND: {
            if (getSn_CR(0) != 0) {
                break;
            }
            releaseTxBuffer(port);
            port_state[port] = TX_ETHERNET;
            break;
        }
        case TX_ETHERNET: {
            uint8_t result = getSn_IR(0) &
                (Sn_IR_SENDOK | Sn_IR_TIMEOUT);

            if (result != 0) {
                setSn_IR(0, result);
                port_state[port] = PORT_IDLE;
            }
            break;
        }
        case PORT_ERROR:
            wizDeselect();
            Error_Handler();
            break;
    }
}
void resetMacTable(){
	for(int k = 0; k < max; k++){
		if (forwarding[k].isUsed && (TIM5->CNT - forwarding[k].last_seen) > 480){
			forwarding[k].isUsed = 0;
		}
	}
	theState = 0;
}
void goToSleep(){
	if (theState) {
	        return;
	    }
	    for (uint8_t port = 0; port < PORT_COUNT; port++) {
	        if (!isEmpty(port) || port_state[port] != PORT_IDLE || rx_requested[port] ||
	            HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_7 << port)  == GPIO_PIN_RESET) {
	            return;
	        }
	    }
	    __DSB();
	    __WFE();
}
int main(void) {
  HAL_Init();
  SystemClock_Config();
  MX_GPIO_Init();
  MX_DMA_Init();
  MX_SPI1_Init();
  MX_SPI2_Init();
  MX_SPI3_Init();
  personalConfig();
  W5500_ResetAll();
  W5500_Setup();
  for (uint8_t port = 0; port < PORT_COUNT; port++) {
      W5500_Init(port);
  }
  volatile uint8_t switchState = 0;
  while (1)
  {
	  switch(switchState){
	  case 0:
		  if(theState){
			  resetMacTable();
			  theState = 0;
		  }
		  switchState = 1;
		  break;
	  case 1:
		  if(PORT_COUNT < 1){
		  			  switchState = 2;
		  			  break;
		  		  }
		  servicePort(0);
		  switchState = 2;
		  break;
	  case 2:
		  if(PORT_COUNT < 2){
		  			  switchState = 3;
		  			  break;
		  }
		  servicePort(1);
		  switchState = 3;
		  break;
	  case 3:
		  if(PORT_COUNT < 3){
			  switchState = 4;
			  break;
		  }
		  servicePort(2);
		  switchState = 4;
		  break;
	  case 4:
		     for (uint8_t port = 0; port < PORT_COUNT; port++) {
		         processPort(port);
		     }
		     for (uint8_t port = 0; port < PORT_COUNT; port++) {
		         startRx(port);
		     }
		  //goToSleep();
		  switchState = 0;
		  break;
	  }
  }
  /* USER CODE END 3 */
}

void TIM5_IRQHandler(void) {
    if (TIM5->SR & TIM_SR_CC1IF) {
    	theState = 1;
        // Clear compare interrupt flag
    	TIM5->CCR1 += 120;
        TIM5->SR = ~TIM_SR_CC1IF;
    }
    __DMB();
    __SEV();
}
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin) {
    switch (GPIO_Pin) {
        case GPIO_PIN_7:
            rx_requested[0] = 1;
            break;

        case GPIO_PIN_8:
            rx_requested[1] = 1;
            break;

        case GPIO_PIN_9:
            rx_requested[2] = 1;
            break;
    }
    __DMB();
    __SEV();
}
void HAL_SPI_TxRxCpltCallback(SPI_HandleTypeDef* hspi) {
    if (hspi->Instance == SPI1) {
        port_state[0] = RX_DONE;
    }
    else if (hspi->Instance == SPI2) {
        port_state[1] = RX_DONE;
    }
    else if (hspi->Instance == SPI3) {
        port_state[2] = RX_DONE;
    }
    __DMB();
    __SEV();
}
void HAL_SPI_TxCpltCallback(SPI_HandleTypeDef* hspi) {
    if (hspi->Instance == SPI1) {
        port_state[0] = TX_DONE;
    }
    else if (hspi->Instance == SPI2) {
        port_state[1] = TX_DONE;
    }
    else if (hspi->Instance == SPI3) {
        port_state[2] = TX_DONE;
    }
    __DMB();
    __SEV();
}

void HAL_SPI_ErrorCallback(SPI_HandleTypeDef *hspi) {
    if (hspi->Instance == SPI1) {
        port_state[0] = PORT_ERROR;
    }
    else if (hspi->Instance == SPI2) {
        port_state[1] = PORT_ERROR;
    }
    else if (hspi->Instance == SPI3) {
        port_state[2] = PORT_ERROR;
    }
    __DMB();
    __SEV();
}

// wiznet code i will use to intialize the W5500 since its very heavy to do and some useful functions
// https://github.com/Wiznet/ioLibrary_Driver
// used some to help me get the functions i need so I dont need to write driver code myself since all i want to do is implement forwarding logic
// not spending my weekened
// i wanted my code to be asyrhnous via DMA
// wiznet code blocks the loop while DMA doesnt but
// in order to initilize the W5500 i need to send some dummy data
// I also need to read the packet size too
void startRx(uint8_t port) {
    if (port_state[port] != PORT_IDLE) {
        return;
    }
    if (!rx_requested[port] &&
        HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_7 << port)
            != GPIO_PIN_RESET) {

        return;
    }
    dmaBuffer *pkt = get_b(port);
    if (pkt == 0x0) {
        return;
    }
    active_port = port;
    if (getSn_CR(0) != 0) {
        return;
    }
    // Clear receive notification before inspecting RX memory.
    rx_requested[port] = 0;
    setSn_IR(0, Sn_IR_RECV);
    uint16_t length = readLen(port);
    if (length == 0) {

        // Retry later if unread bytes remain.
        if (getSn_RX_RSR(0) != 0) {
            rx_requested[port] = 1;
        }

        return;
    }
    pkt->packet_length = length;
    // Skip the two-byte MACRAW length header.
    uint16_t address = packet_pointer[port] + 2U;

    uint8_t header[3] = {
        (uint8_t)(address >> 8),
        (uint8_t)address,
        (WIZCHIP_RXBUF_BLOCK(0) << 3) |
        _W5500_SPI_READ_
    };

    HAL_GPIO_WritePin(
        GPIOA, csPins[port], GPIO_PIN_RESET
    );

    if (HAL_SPI_Transmit(
        spiPorts[port],
        header,
        sizeof(header),
        100
    ) != HAL_OK) {

        HAL_GPIO_WritePin(
            GPIOA, csPins[port], GPIO_PIN_SET
        );

        Error_Handler();
        return;
    }
    port_state[port] = RX_DMA;
    if (HAL_SPI_TransmitReceive_DMA(
        spiPorts[port],
        rxDummy,
        pkt->portBuffer,
        pkt->packet_length
    ) != HAL_OK) {

        HAL_GPIO_WritePin(
            GPIOA, csPins[port], GPIO_PIN_SET
        );
        port_state[port] = PORT_ERROR;
        Error_Handler();
    }
}

static void wizSelect(void){
    HAL_GPIO_WritePin(
        GPIOA, csPins[active_port], GPIO_PIN_RESET
    );
}

static void wizDeselect(void){
    HAL_GPIO_WritePin(
        GPIOA, csPins[active_port], GPIO_PIN_SET
    );
}

static uint8_t wizRead(void){
    uint8_t dummy = 0;
    uint8_t data = 0;

    if (HAL_SPI_TransmitReceive(
        spiPorts[active_port],
        &dummy,
        &data,
        1,
        100
    ) != HAL_OK) {
        Error_Handler();
    }
    return data;
}

static void wizWrite(uint8_t data)
{
    if (HAL_SPI_Transmit(
        spiPorts[active_port],
        &data,
        1,
        100
    ) != HAL_OK) {
        Error_Handler();
    }
}
void releaseTxBuffer(uint8_t dest){
    uint8_t src = tx_src_port[dest];
    // Destination no longer needs source buffer.
    forwarding_mask[src] &= ~(1U << dest);
    // Release only when every destination is done.
    if (forwarding_mask[src] == 0) {
        setFront(src);
    }
}

void startTx(uint8_t dest,
             uint8_t src,
             dmaBuffer *pkt)
{
    if (port_state[dest] != PORT_IDLE) {
        return;
    }

    active_port = dest;

    if (getSn_TX_FSR(0) < pkt->packet_length) {
        return;
    }

    if (getSn_CR(0) != 0) {
        return;
    }

    setSn_IR(0, Sn_IR_SENDOK | Sn_IR_TIMEOUT);

    packet_pointer[dest] = getSn_TX_WR(0);
    tx_src_port[dest] = src;

    uint8_t header[3] = {
        (uint8_t)(packet_pointer[dest] >> 8),
        (uint8_t)packet_pointer[dest],
        (WIZCHIP_TXBUF_BLOCK(0) << 3) |
        _W5500_SPI_WRITE_
    };

    HAL_GPIO_WritePin(
        GPIOA, csPins[dest], GPIO_PIN_RESET
    );

    if (HAL_SPI_Transmit(
        spiPorts[dest],
        header,
        sizeof(header),
        100
    ) != HAL_OK) {

        HAL_GPIO_WritePin(
            GPIOA, csPins[dest], GPIO_PIN_SET
        );

        Error_Handler();
        return;
    }

    port_state[dest] = TX_DMA;

    if (HAL_SPI_Transmit_DMA(
        spiPorts[dest],
        pkt->portBuffer,
        pkt->packet_length
    ) != HAL_OK) {

        HAL_GPIO_WritePin(
            GPIOA, csPins[dest], GPIO_PIN_SET
        );

        port_state[dest] = PORT_ERROR;
        Error_Handler();
    }
}
uint16_t readLen(uint8_t port) {
    active_port = port;
    uint16_t available = getSn_RX_RSR(0);
    if (available < 2U) {
        return 0;
    }
    packet_pointer[port] = getSn_RX_RD(0);
    uint8_t header[2];
    uint32_t address =
        ((uint32_t)packet_pointer[port] << 8) |
        (WIZCHIP_RXBUF_BLOCK(0) << 3);
    WIZCHIP_READ_BUF(address, header, 2);
    uint16_t length =
        ((uint16_t)header[0] << 8) | header[1];
    if (length < 16U ||
        length > MAX_PACKET_SIZE + 2U ||
        length > available) {
        return 0;
    }
    return length - 2U;
}

void W5500_ResetAll(void) {
    // Deselect all W5500 modules.
    HAL_GPIO_WritePin(
        GPIOA,
        GPIO_PIN_7 | GPIO_PIN_8 | GPIO_PIN_9,
        GPIO_PIN_SET
    );
    // Assert hardware reset.
    HAL_GPIO_WritePin(
        GPIOA,
        GPIO_PIN_10 | GPIO_PIN_11 | GPIO_PIN_12,
        GPIO_PIN_RESET
    );
    HAL_Delay(10);
    // Release hardware reset.
    HAL_GPIO_WritePin(
        GPIOA,
        GPIO_PIN_10 | GPIO_PIN_11 | GPIO_PIN_12,
        GPIO_PIN_SET
    );
    HAL_Delay(100);
}
void W5500_Setup(void) {
    reg_wizchip_cs_cbfunc(wizSelect, wizDeselect);
    reg_wizchip_spi_cbfunc(wizRead, wizWrite);
}
void W5500_Init(uint8_t port) {
		active_port = port;
	    uint8_t memory[8] = {
	        16, 0, 0, 0, 0, 0, 0, 0
	    };
	    uint8_t mac[6] = {
	        0x02, 0x00, 0x00,
	        0x00, 0x00, port + 1
	    };
	    // Verify SPI communication.
	    if (getVERSIONR() != 0x04U) {
	        Error_Handler();
	    }
	    // Allocate 16 KB TX and 16 KB RX to socket 0.
	    if (wizchip_init(memory, memory) != 0) {
	        Error_Handler();
	    }
	    setSHAR(mac);
	    // MACRAW mode without filtering.
	    setSn_MR(0, Sn_MR_MACRAW);
	    // Clear previous interrupt flags.
	    setSn_IR(0, 0x1F);
	    // Open socket 0.
	    setSn_CR(0, Sn_CR_OPEN);
	    uint32_t start = HAL_GetTick();
	    while (getSn_CR(0) != 0 ||
	           getSn_SR(0) != SOCK_MACRAW) {

	        if (HAL_GetTick() - start >= 100U) {
	            Error_Handler();
	        }
	    }
	    // Enable receive interrupts.
	    setSn_IMR(0, Sn_IR_RECV);
	    setSIMR(0x01);
	    rx_requested[port] = 1;
}
void SystemClock_Config(void) {
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE2);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLM = 16;
  RCC_OscInitStruct.PLL.PLLN = 336;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV4;
  RCC_OscInitStruct.PLL.PLLQ = 4;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
}
//this one my own just like the tim timer  setup myself
void personalConfig(){
	//accoridng to google this is a setting I need to enable for this called DBGMCU_CR that allows the debugger to handle this
		DBGMCU->CR |= (1 << 0);
	    RCC->APB1ENR |= RCC_APB1ENR_TIM2EN |
	                    RCC_APB1ENR_TIM5EN;
	    TIM2->CR1 = 0;
	    TIM2->CR2 = 0;
	    TIM2->PSC = 8399;
	    TIM2->ARR = 9999;
	    // Load prescaler and auto-reload registers
	    TIM2->EGR = TIM_EGR_UG;
	    // Clear initialization update flag
	    TIM2->SR = 0;
	    // Output update events through TRGO
	    TIM2->CR2 |= TIM_CR2_MMS_1;
	    TIM5->CR1 = 0;
	    TIM5->CR2 = 0;
	    TIM5->PSC = 0;
	    TIM5->ARR = 0xFFFFFFFF;
	    TIM5->CNT = 0;
	    // Compare match at 120 seconds
	    TIM5->CCR1 = 120;
	    // ITR0 = TIM2_TRGO
	    // SMS = 111 = External Clock Mode 1
	    TIM5->SMCR = TIM_SMCR_SMS_2 |
	                 TIM_SMCR_SMS_1 |
	                 TIM_SMCR_SMS_0;

	    // Enable capture/compare 1 interrupt
	    TIM5->DIER |= TIM_DIER_CC1IE;
	    // Clear pending timer flags
	    TIM5->SR = 0;
    // Enable TIM5 interrupt in NVIC and interupt for w5500
	    NVIC_SetPriority(TIM5_IRQn, 4);
	    NVIC_EnableIRQ(TIM5_IRQn);
        // Start slave timer first
        TIM5->CR1 |= TIM_CR1_CEN;
        // Start master timer
        TIM2->CR1 |= TIM_CR1_CEN;
}

void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT

void assert_failed(uint8_t *file, uint32_t line)
{
}
#endif /* USE_FULL_ASSERT */

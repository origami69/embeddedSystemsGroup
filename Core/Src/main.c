#include "main.h"
#include "dma.h"
#include "spi.h"
#include "gpio.h"
#include "wizchip_conf.h"
#include "w5500.h"
#include <stdint.h>
#include <string.h>
#define PORT_COUNT        3
#define QUEUE_MAX_SIZE    16
#define HASHMAP_MAX_SIZE  127
#define MAC_ADDRESS_SIZE  6
#define MAX_PACKET_SIZE   1524
// https://docs.wiznet.io/pdf-viewer?file=%2Fimg%2Fproducts%2Fw5500%2FW5500_ds_v110e.pdf
// the biggest problem is that the w5500 is not able to support
// receiving and sending packets at the same time which is why i
// i have to maintain so many state variables
// i am really mad about this but whatever next time i will learn to
// read carefully
// important reference saved
// put into queue we have the data live here
typedef struct dmaBuffer {
	_Alignas(4) uint8_t  portBuffer[MAX_PACKET_SIZE];
	uint16_t packet_length;
} dmaBuffer;
//put this into hashmap since it is for forwarding
typedef struct macStruct {
	uint32_t last_seen;
	uint8_t  mac_address[6];
	uint8_t  port;
	uint8_t  isUsed;
} macStruct;
// for the mac table cleanup small and simple
volatile uint8_t theState = 0;
// important handlers i will need to send and recieving
static SPI_HandleTypeDef *const spiPorts[3] = {
    &hspi1,
    &hspi2,
    &hspi3
};
// maps port number to pin easy peasy
static const uint16_t csPins[3] = {
    GPIO_PIN_7,
    GPIO_PIN_8,
    GPIO_PIN_9
};
// different types of SPI states i need to track
enum {
    PORT_IDLE = 0,
    RX_DMA,
    RX_DONE,
    RX_COMMAND,
    TX_DMA,
    TX_DONE,
    TX_COMMAND,
    PORT_ERROR
};
// i separated ethernet states from SPI so we can
// we can operate independently from one another
// this allows me to lookahead by 1 a simple optimization
enum {
    ETH_IDLE = 0,
    ETH_TRANSMITTING
};
// most important read each state carefully otherwise you will suffer later!
// this tells me what spi is doing
static volatile uint8_t portState[3] = {0};
// this tells me a recieve was notified
static volatile uint8_t rxRequested[3] = {0};
// this keeps track which of the queue source of each transmission
static uint8_t srcPort[3] = {0};
// this handles any remaining forwarding destinations
static uint8_t theMask[3] = {0};
// current w5500 memory offset
static uint16_t memOffset[3] = {0};
// ethernet transmission state so w5500 to pc
static uint8_t etherState[3] = {0};
// tells me wether TX is done so i can lookahead
static uint8_t txReady[3] = {0};
// the w5500 memory offset of current frame 
static uint16_t txEnded[3] = {0};
// this allows me to add fairness to the scheduler since we want to avoid starvation 
// RX TX RX TX RX TX
static uint8_t lastTx[3] = {0};
// this is dummy data needed for w5500
static uint8_t rxDummy[MAX_PACKET_SIZE] = {0};
// just tracking port were on now
static uint8_t activePort = 0;
// hashmap we use a special hash method https://www.isthe.com/chongo/tech/comp/fnv/#FNV-param
static macStruct forwarding[HASHMAP_MAX_SIZE];
uint8_t max = HASHMAP_MAX_SIZE;
// using the traditional hash method for FNV-1A
uint32_t hashValue(uint8_t* arrs) {
    uint32_t h = 2166136261;
    for(uint8_t i = 0; i < 6; i++){
        h = (h ^ arrs[i]) * 16777619;
    }
    return h % max;
}
// we look for an empty spot and return a pointer so we can write it ourselves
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
// this will look for a specific mac address and return a pointer to its location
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
	// stores the front posistions to our queue
	volatile uint8_t fronters[PORT_COUNT] = {0};
	// stores the back posistions to our queue
    volatile uint8_t backers[PORT_COUNT] = {0};
    const uint8_t capacity = QUEUE_MAX_SIZE;
    uint8_t isFull(uint8_t selector) {
        return ((backers[selector] + 1) & (capacity - 1)) == fronters[selector];
    }
    uint8_t isEmpty(uint8_t selectors) {
        return fronters[selectors] == backers[selectors];
    }
    // will put the length to the back sice DMA will handle adding
    // packets inside eache buffer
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
    // pretty much gets the pointer at the front without incrementing
    dmaBuffer* get_h(uint8_t selector) {
        return &myList[selector][fronters[selector]];
    }
    // this will increment front and let data be overwritten
    void setFront(uint8_t selector){
    	fronters[selector] = (fronters[selector] + 1) & (capacity - 1);
    }
    // this will get us the pointer to the item at the back posistion
    dmaBuffer* get_b(uint8_t selector) {
        if (isFull(selector)) {
            return 0x0;
        }
        return &myList[selector][backers[selector]];
    }
// this will be the extra wiznet code i needed so i
// can make this shit work I had a lot of help from looking things up
// do not expect me to make firmware for this
// this sets the settings for clock
void SystemClock_Config(void);
// setup for tim timers since i use my own setup not HALS
void personalConfig(void);
//
void W5500_ResetAll(void);
// allows me to use my custom
void W5500_Setup(void);
// this will intilaize each port
void W5500_Init(uint8_t port);
// callback in wiznet so it uses 16bits for reading
static void wizReadBurst(uint8_t *buf, uint16_t len);
// callback in wiznet so it uses 16bits for writing
static void wizWriteBurst(uint8_t *buf, uint16_t len);
// selects the chip select using low
static void wizSelect(void);
// to set current chip select off by setting high
static void wizDeselect(void);
// read funtion it is slow so only use it if only need the first two bytes
static uint8_t wizRead(void);
// this is also slow only use this write if we want to write a small amount
static void wizWrite(uint8_t data);
// this helps me get the Length from w5500 chip very useful
uint16_t readLen(uint8_t port);
// starts reciving packets this was rewritten so i can use HAL instead with DMA
void startRx(uint8_t port);
// starts sending packets this was rewritten so i can use HAL instead with DMA
void startTx(uint8_t dest, uint8_t src, dmaBuffer *pkt);

// this is my actual logic for each port
// this for adding mac addresses and their ports and last seen
void addMacAddress(uint8_t port, dmaBuffer *pkt){
	// get the source mac addresses
	uint8_t *src = &pkt->portBuffer[6];
	// checks if its uni cast or multi cast since FFFFFF doesnt need to be saved
	if (!(src[0] & 1)) {
		// see if the mac address exist first
		macStruct *entry = get(src);
		// find a good spot if we dont have one
		if (entry == 0x0) {
			entry = insert(src);
		}
		// if we do have a spot on the table then assign it even if its a duplicate
		// since we update the last seen variable too
		if(entry != 0x0) {
			memcpy(entry->mac_address, src, 6);
			entry->port = port;
			entry->last_seen = TIM5->CNT;
			entry->isUsed = 1;
		}
	}
}
// this function will determine which ports need to be
// forwarded and will handle the sending packets part
void processPort(uint8_t port) {
	// if its empty then we can return since nothing to process
    if (isEmpty(port)) {
        return;
    }
    // get the packet
    dmaBuffer *pkt = get_h(port);
    // this checks if the mask is 0 since if its not 0 then we already did the processing
    if (theMask[port] == 0) {
    	// check if packet is appropriate size otherwise throw the packet away
        if (pkt->packet_length < 14 || pkt->packet_length > MAX_PACKET_SIZE) {
            setFront(port);
            return;
        }
        // get destination mac addresses
        uint8_t *dst = &pkt->portBuffer[0];
        // checks also if the destination is FFFFFF remember thats for multicasting
        macStruct *forwardTo = 0x0;
        if (!(dst[0] & 1)) {
        	// get port we want to send to from mac address table
            forwardTo = get(dst);
        }
        // if forwardTo is 0 that means the user doesnt exist then we will just send to everyone
        // example mask becomes if src port is 0-> 110, src is 1 -> 101, 2 -> 011 everyone but ourselves
        // this makes it east to know who to send to
        if (forwardTo == 0x0) {
            theMask[port] = ((1 << PORT_COUNT) - 1) & ~(1 << port);
        } else if (forwardTo->port == port) {
        	// we should not allow a port to send to itself wtf
            setFront(port);
            return;
        } else {
        	// if were doing unicast then we only need to send to 1 person
            theMask[port] = 1 << forwardTo->port;
        }
    }
    // we can start transmitting any of packets that we need to
    for (uint8_t dest = 0; dest < PORT_COUNT; dest++) {
    	// this will tell us if we still need to send packets remember doing this once wont work
    	// since another port can be busy
    	 if (theMask[port] & (1 << dest)) {
    		 startTx(dest, port, pkt);
    	 }
    }
}
// this is for managing the different spi and ethernet port states very important
void servicePort(uint8_t port) {
	// set active port normal behavior
    activePort = port;
    switch (portState[port]) {
    	// we dont need to handle these
        case PORT_IDLE:
        case RX_DMA:
        case TX_DMA:
            break;
        // this tells me we have gotton a packet and start processing here
        case RX_DONE: {
        	// deselect current chip select
            wizDeselect();
            // get the packet we will process now
            dmaBuffer *pkt = get_b(port);
            // this advances the posistion we are reading from in the w5500
            setSn_RX_RD(0,
                (uint16_t)(memOffset[port] +
                pkt->packet_length + 2));
            // this will tell the w5500 we are done with that packet
            // so it can make room for other packets
            setSn_CR(0, Sn_CR_RECV);
            // this allows our state machine to go to next step in state machine
            // spi is not availble yet till w5500 tells us
            portState[port] = RX_COMMAND;
            break;
        }
        // this handles the start of a new packet
        case RX_COMMAND: {
        	// we need to wait if the w5500 is ready for a new command here
            if (getSn_CR(0) != 0) {
                break;
            }
            // get new packet
            dmaBuffer *pkt = get_b(port);
            // add him to table if we can
            addMacAddress(port, pkt);
            // put him at the end of our queue
            push_b(pkt->packet_length, port);
            //  this lets everyone know we have
            rxRequested[port] = 1;
            // change to idle since spi is now avalible
            portState[port] = PORT_IDLE;
            break;
        }
        // transmission into w5500 tx or recv command is done we can release TX set port state to idle,
        case TX_DONE: {
        	// we can deselect the port
        	wizDeselect();
        	dmaBuffer *pkt = get_h(srcPort[port]);
        	// we need to change the offset since this points to where in memory we are for
        	// the w5500 some easy math just currentOffset + pkt->length
        	txEnded[port] = (uint16_t)(memOffset[port] + pkt->packet_length);
        	// set tx as ready for sending another packet via ethernet
        	txReady[port] = 1;
        	// release the source ports mask at this port
        	uint8_t src = srcPort[port];
        	theMask[src] &= ~(1 << port);
        	if (theMask[src] == 0) {
        		// if its 0 we are done with this packet
        		setFront(src);
        	}
        	// since were done we are now idle
        	portState[port] = PORT_IDLE;
        	break;
        }
        // w5500 send command or is now done sending a packet on the w5500
        case TX_COMMAND: {
        	// checks if w5500 is ready for a new command
            if (getSn_CR(0) != 0) {
                break;
            }
            // port is ready for new spi commands
            portState[port] = PORT_IDLE;
            break;
        }
        // this is what i talked about when bricking
        case PORT_ERROR:
            wizDeselect();
            Error_Handler();
            break;
    }
    // this is where I do a look ahead
    // which is why i seperated Ethernet state from spi
    if (portState[port] != PORT_IDLE) {
    	return;
    }
    // just keeping track of the ports we go through at each stage
    activePort = port;
    // checks for previous tranmission state
    if (etherState[port] == ETH_TRANSMITTING) {
    	// checks completion and timeout results since either state can happen during transmission
    	uint8_t result = getSn_IR(0) & (Sn_IR_SENDOK | Sn_IR_TIMEOUT);
    	// if its 0 then nothing has happened wait a bit longer
    	if (result == 0) {
    		return;
    	}
    	// clear interrupt flags for those results
    	setSn_IR(0, result);
    	// if result timed out i will just crash the program for now
    	if (result & Sn_IR_TIMEOUT) {
    		portState[port] = PORT_ERROR;
    		return;
    	}
    	// if not timed out we set ETH to idle since we have finished transmission
    	etherState[port] = ETH_IDLE;
    }
    // check if there is aactually a packet ready to send
    if (!txReady[port]) {
    	return;
    }
    // we need to check with w5500 if we can send another command
    if (getSn_CR(0) != 0) {
    	return;
    }
    // checks if transmission data has all been cleaned up
    // otherwise we have a problem for now i dont want to solve this problem
    // if someone else uses this code feel free to do whatever u want i dont care
    if (getSn_TX_RD(0) != getSn_TX_WR(0)) {
    	portState[port] = PORT_ERROR;
    	return;
    }
    // we advance w5500 write pointer here since we passed all checks
    setSn_TX_WR(0, txEnded[port]);
    // now tell w5500 to send the frame
    setSn_CR(0, Sn_CR_SEND);
    // transmission is no longer availble so set to 0
    txReady[port] = 0;
    // we are now gonna be transmitting
    etherState[port] = ETH_TRANSMITTING;
    // we will now wait in tx, that will handle the results of send command
    portState[port] = TX_COMMAND;
}
// this will just remove old entries for now
void resetMacTable(){
	// go throught each mac address and see if its too old and needs to be thrown out
	for(int k = 0; k < max; k++){
		if (forwarding[k].isUsed && (TIM5->CNT - forwarding[k].last_seen) > 480){
			forwarding[k].isUsed = 0;
		}
	}
	// set my state back to 0
	theState = 0;
}
// sleeps if we can and waits for an event
void goToSleep(){
	if (theState) {
		return;
	}
	for (uint8_t port = 0; port < PORT_COUNT; port++) {
		if (!isEmpty(port) || portState[port] != PORT_IDLE || rxRequested[port] ||
				!(GPIOB->IDR & (GPIO_PIN_7 << port)) || etherState[port] != ETH_IDLE ||
				txReady[port]) {
	            return;
		}
	}
	__DSB();
	__WFE();
}
int main(void) {
 // initilizing funtions from many alot of the
 // code we got from HAL or WIZNET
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
  uint8_t first_port = 0;
  while (1) {
	  // this will call every two minutes to clean my mac adress table
	  if(theState){
		  resetMacTable();
	  }
	  // this allows me to update the states of all the ports and handle forwarding too
	  // this also handles if we have finished a ports receiving or sending of packets
	  // pretty much the main state machine
	  for(int j = 0; j < PORT_COUNT; j++){
		  servicePort((first_port + j) % PORT_COUNT);
	  }
	  // we will check each port and see if we need to send a packet or can send a packet
	  for(int j = 0; j < PORT_COUNT; j++){
		  processPort((first_port + j) % PORT_COUNT);
	  }
	  // we can start receving packets here if we can since some ports will taken
	  for(int j = 0; j < PORT_COUNT; j++){
		  startRx((first_port + j) % PORT_COUNT);
	  }
	  // this is so everyone gets a fair chance to go first
	  first_port = (first_port + 1) % PORT_COUNT;
	  // just a sleep but most likely would not be sleeping
	  goToSleep();
  }
  /* USER CODE END 3 */
}
// this is so we are able to clean the mac table every two minutes
void TIM5_IRQHandler(void) {
    if (TIM5->SR & TIM_SR_CC1IF) {
    	theState = 1;
    	TIM5->CCR1 += 120;
        TIM5->SR = ~TIM_SR_CC1IF;
    }
    __DMB();
    __SEV();
}
// this will tell me we have gotton a packet
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin) {
    switch (GPIO_Pin) {
        case GPIO_PIN_7:
            rxRequested[0] = 1;
            break;
        case GPIO_PIN_8:
            rxRequested[1] = 1;
            break;
        case GPIO_PIN_9:
            rxRequested[2] = 1;
            break;
    }
    __DMB();
    __SEV();
}
// this will tell me when when we have finished getting a packet and ready for the next
void HAL_SPI_TxRxCpltCallback(SPI_HandleTypeDef* hspi) {
    if (hspi->Instance == SPI1) {
        portState[0] = RX_DONE;
    }
    else if (hspi->Instance == SPI2) {
        portState[1] = RX_DONE;
    }
    else if (hspi->Instance == SPI3) {
        portState[2] = RX_DONE;
    }
    __DMB();
    __SEV();
}
// this will tell me when a packet is done sending and spi is ready to send the next packet
void HAL_SPI_TxCpltCallback(SPI_HandleTypeDef* hspi) {
    if (hspi->Instance == SPI1) {
        portState[0] = TX_DONE;
    }
    else if (hspi->Instance == SPI2) {
        portState[1] = TX_DONE;
    }
    else if (hspi->Instance == SPI3) {
        portState[2] = TX_DONE;
    }
    __DMB();
    __SEV();
}
// for now if we get an error i will just brick the stm32 by going to error handler
void HAL_SPI_ErrorCallback(SPI_HandleTypeDef *hspi) {
    if (hspi->Instance == SPI1) {
        portState[0] = PORT_ERROR;
    }
    else if (hspi->Instance == SPI2) {
        portState[1] = PORT_ERROR;
    }
    else if (hspi->Instance == SPI3) {
        portState[2] = PORT_ERROR;
    }
    __DMB();
    __SEV();
}

// wiznet code i will use to intialize the W5500 since its very heavy to do and some useful functions
// https://github.com/Wiznet/ioLibrary_Driver
// used some to help me get the functions i need so I dont need to write driver code myself since all i want to do is implement forwarding logic
// not spending my weekened in this hell hole so please give mercy
// i wanted my code to be asyrhnous via DMA instead of using the normal send and receive from
// the library i replaced it with HALS DMA TRANSMIT and RECEIVE
// wiznet code blocks the loop while DMA doesnt
// descriptons are above
void startRx(uint8_t port) {
    if (portState[port] != PORT_IDLE) {
        return;
    }
    if (!rxRequested[port] && (GPIOB->IDR & (GPIO_PIN_7 << port))) {
        return;
    }
    dmaBuffer *pkt = get_b(port);
    if (pkt == 0x0) {
        return;
    }
    activePort = port;
    if (getSn_CR(0) != 0) {
        return;
    }
    rxRequested[port] = 0;
    setSn_IR(0, Sn_IR_RECV);
    uint16_t length = readLen(port);
    if (length == 0) {
        if (getSn_RX_RSR(0) != 0) {
            rxRequested[port] = 1;
        }
        return;
    }
    pkt->packet_length = length;
    uint16_t address = memOffset[port] + 2;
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
    lastTx[port] = 0;
    portState[port] = RX_DMA;
    if (HAL_SPI_TransmitReceive_DMA(
        spiPorts[port],
        rxDummy,
        pkt->portBuffer,
        pkt->packet_length
    ) != HAL_OK) {

        HAL_GPIO_WritePin(
            GPIOA, csPins[port], GPIO_PIN_SET
        );
        portState[port] = PORT_ERROR;
        Error_Handler();
    }
}

static void wizSelect(void){
	GPIOA->BSRR = (uint32_t)csPins[activePort] << 16;
}

static void wizDeselect(void){
	GPIOA->BSRR = csPins[activePort];
}
static uint8_t wizRead(void){
    uint8_t dummy = 0;
    uint8_t data = 0;
    if (HAL_SPI_TransmitReceive(
        spiPorts[activePort],
        &dummy,
        &data,
        1,
        100
    ) != HAL_OK) {
        Error_Handler();
    }
    return data;
}
static void wizWrite(uint8_t data) {
    if (HAL_SPI_Transmit(
        spiPorts[activePort],
        &data,
        1,
        100
    ) != HAL_OK) {
        Error_Handler();
    }
}

void startTx(uint8_t dest, uint8_t src, dmaBuffer *pkt){
    if (portState[dest] != PORT_IDLE) {
        return;
    }
    if (txReady[dest]) {
    	return;
    }
    if (lastTx[dest] && (rxRequested[dest] || !(GPIOB->IDR & (GPIO_PIN_7 << dest))) && !isFull(dest)) {
        return;
    }
    activePort = dest;
    if (getSn_TX_FSR(0) < pkt->packet_length) {
        return;
    }
    if (getSn_CR(0) != 0) {
        return;
    }
    memOffset[dest] = getSn_TX_WR(0);
    srcPort[dest] = src;
    uint8_t header[3] = {
        (uint8_t)(memOffset[dest] >> 8),
        (uint8_t)memOffset[dest],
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
    lastTx[dest] = 1;
    portState[dest] = TX_DMA;
    if (HAL_SPI_Transmit_DMA(
        spiPorts[dest],
        pkt->portBuffer,
        pkt->packet_length
    ) != HAL_OK) {
        HAL_GPIO_WritePin(
            GPIOA, csPins[dest], GPIO_PIN_SET
        );
        portState[dest] = PORT_ERROR;
        Error_Handler();
    }
}
uint16_t readLen(uint8_t port) {
    activePort = port;
    uint16_t available = getSn_RX_RSR(0);
    if (available < 2) {
        return 0;
    }
    memOffset[port] = getSn_RX_RD(0);
    uint8_t header[2];
    uint32_t address =
        ((uint32_t)memOffset[port] << 8) |
        (WIZCHIP_RXBUF_BLOCK(0) << 3);
    WIZCHIP_READ_BUF(address, header, 2);
    uint16_t length =
        ((uint16_t)header[0] << 8) | header[1];
    if (length < 16 ||
        length > MAX_PACKET_SIZE + 2 ||
        length > available) {
        return 0;
    }
    return length - 2;
}

void W5500_ResetAll(void) {
    HAL_GPIO_WritePin(
        GPIOA,
        GPIO_PIN_7 | GPIO_PIN_8 | GPIO_PIN_9,
        GPIO_PIN_SET
    );
    HAL_GPIO_WritePin(
        GPIOA,
        GPIO_PIN_10 | GPIO_PIN_11 | GPIO_PIN_12,
        GPIO_PIN_RESET
    );
    HAL_Delay(10);
    HAL_GPIO_WritePin(
        GPIOA,
        GPIO_PIN_10 | GPIO_PIN_11 | GPIO_PIN_12,
        GPIO_PIN_SET
    );
    HAL_Delay(100);
}
static void wizReadBurst(uint8_t *buf, uint16_t len) {
    memset(buf, 0, len);
    if (HAL_SPI_TransmitReceive(
        spiPorts[activePort],
        buf,
        buf,
        len,
        100
    ) != HAL_OK) {
        Error_Handler();
    }
}

static void wizWriteBurst(uint8_t *buf, uint16_t len) {
    if (HAL_SPI_Transmit(
        spiPorts[activePort],
        buf,
        len,
        100
    ) != HAL_OK) {
        Error_Handler();
    }
}
void W5500_Setup(void) {
	reg_wizchip_cs_cbfunc(wizSelect, wizDeselect);
	reg_wizchip_spi_cbfunc(wizRead, wizWrite);
	reg_wizchip_spiburst_cbfunc(wizReadBurst, wizWriteBurst);
}
void W5500_Init(uint8_t port) {
		activePort = port;
	    uint8_t memory[8] = {
	        16, 0, 0, 0, 0, 0, 0, 0
	    };
	    uint8_t mac[6] = {
	        0x02, 0x00, 0x00,
	        0x00, 0x00, port + 1
	    };
	    if (getVERSIONR() != 0x04) {
	        Error_Handler();
	    }
	    if (wizchip_init(memory, memory) != 0) {
	        Error_Handler();
	    }
	    setSHAR(mac);
	    setSn_MR(0, Sn_MR_MACRAW);
	    setSn_IR(0, 0x1F);
	    setSn_CR(0, Sn_CR_OPEN);
	    uint32_t start = HAL_GetTick();
	    while (getSn_CR(0) != 0 ||
	           getSn_SR(0) != SOCK_MACRAW) {

	        if (HAL_GetTick() - start >= 100) {
	            Error_Handler();
	        }
	    }
	    setSn_IMR(0, Sn_IR_RECV);
	    setSIMR(0x01);
	    rxRequested[port] = 1;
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
//this one my own just like the tim timer  setup myself i copy and pasted from previous project
void personalConfig(){
	//accoridng to google this is a setting I need to enable for this called DBGMCU_CR that allows the debugger to handle this
		DBGMCU->CR |= (1 << 0);
	    RCC->APB1ENR |= RCC_APB1ENR_TIM2EN | RCC_APB1ENR_TIM5EN;
	    TIM2->CR1 = 0;
	    TIM2->CR2 = 0;
	    TIM2->PSC = 8399;
	    TIM2->ARR = 9999;
	    TIM2->EGR = TIM_EGR_UG;
	    TIM2->SR = 0;
	    TIM2->CR2 |= TIM_CR2_MMS_1;
	    TIM5->CR1 = 0;
	    TIM5->CR2 = 0;
	    TIM5->PSC = 0;
	    TIM5->ARR = 0xFFFFFFFF;
	    TIM5->CNT = 0;
	    TIM5->CCR1 = 120;
	    TIM5->SMCR = TIM_SMCR_SMS_2 | TIM_SMCR_SMS_1 | TIM_SMCR_SMS_0;
	    TIM5->DIER |= TIM_DIER_CC1IE;
	    TIM5->SR = 0;
	    NVIC_SetPriority(TIM5_IRQn, 4);
	    NVIC_EnableIRQ(TIM5_IRQn);
        TIM5->CR1 |= TIM_CR1_CEN;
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


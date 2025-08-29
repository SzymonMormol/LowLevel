#include <stdio.h>
#include "esp_log.h"
#include <cstring>
#include "string.h"

extern "C"
{
    #include "freertos/FreeRTOS.h"
    #include "freertos/task.h"
    #include "freertos/timers.h"
    #include "freertos/event_groups.h"
    #include "driver/gpio.h"
    #include "driver/uart.h"

    #if CONGIF_FREERTOS_UNICORE
    static const BaseType_t app_cpu = 0;
    #else 
    static const BaseType_t app_cpu = 1;
    #endif
}

static const uint8_t msg_queue_len = 5;
static QueueHandle_t msg_queue1;
static QueueHandle_t msg_queue2;

int counter = 0;

static QueueHandle_t q_lines = xQueueCreate(8, sizeof(char*));
gpio_num_t LED = GPIO_NUM_2;
static TaskHandle_t task_1 = NULL;
static TaskHandle_t task_2 = NULL;
const char msg [] = "dupa1 dupa2 dupa3 dupa4";
int Delay_to_set = 0;
QueueHandle_t uart_queue;
const uart_port_t uart_num = UART_NUM_0;
uart_config_t uart_config = {
    .baud_rate = 115200,
    .data_bits = UART_DATA_8_BITS,
    .parity = UART_PARITY_DISABLE,
    .stop_bits = UART_STOP_BITS_1,
    .flow_ctrl = UART_HW_FLOWCTRL_DISABLE, // ⬅ wyłącz CTS/RTS,  
    .rx_flow_ctrl_thresh = 0,             
    .source_clk = UART_SCLK_APB,   
};

void ReadingFromConsoleTask(void* parameter)
{

    uart_param_config(uart_num, &uart_config);
    //uart_set_pin(UART_NUM_2,17,16,UART_PIN_NO_CHANGE,UART_PIN_NO_CHANGE);

    const int uart_buffer_size = (1024*2);
    uart_driver_install(UART_NUM_0, uart_buffer_size,uart_buffer_size , 10 , &uart_queue, 0);
    uint8_t data[128];

    while(1)
    {
        int len = uart_read_bytes(uart_num , data, 128-1, 10);
        uart_write_bytes(uart_num, (const char*)data,len);
        if(len)
        {
            
                data[len] = '\0';
                ESP_LOGI("TASK1", "RECEVED str %s", (char*) data);
                Delay_to_set = atoi((char*)data);
        }     
        vTaskDelay(100/ portTICK_PERIOD_MS);
        //size_t watermark_words = uxTaskGetStackHighWaterMark(NULL);   // NULL = bierz bieżący task
        //ESP_LOGI("TASK1", "stack min headroom: %u words (%u B)",watermark_words, watermark_words * sizeof(StackType_t));
    }
    
}

void SettingDelayToLED(void* parameter)
{
    
    while(1)
    {
        
        if(Delay_to_set > 0)
        {
            gpio_set_level(LED, 1);
            vTaskDelay(Delay_to_set/ portTICK_PERIOD_MS);
            gpio_set_level(LED, 0);
            vTaskDelay(Delay_to_set / portTICK_PERIOD_MS);
        }
            vTaskDelay(100/ portTICK_PERIOD_MS);
        
    }
}

void toogleLED(void *parameter)
{
    while(1)
    {
        gpio_set_level(LED, 1);
        vTaskDelay(500 /portTICK_PERIOD_MS );
        gpio_set_level(LED, 0);
        vTaskDelay(500 / portTICK_PERIOD_MS);
    }
}

void toogleLED2(void *parameter)
{
    while(1)
    {
        gpio_set_level(LED, 1);
        vTaskDelay(750 / portTICK_PERIOD_MS);
        gpio_set_level(LED, 0);
        vTaskDelay(750 / portTICK_PERIOD_MS);
    }
}

void OptimizedReadingFromConsoleTask(void* parameter)
{
    uart_param_config(uart_num, &uart_config);
    const int uart_buffer_size = (1024*2);
    uart_driver_install(UART_NUM_0, uart_buffer_size,uart_buffer_size , 10 , &uart_queue, 0);
    char data[128];
    uint8_t rx[64];
    size_t idx = 0;

    while(1)
    {
        int n = uart_read_bytes(UART_NUM_0, rx, sizeof(rx), pdMS_TO_TICKS(20));
        for (int i = 0; i < n; ++i) 
        {
            uint8_t c = rx[i];

            if (c == '\r' || c == '\n') 
            {                
                if (idx == 0) continue;                   
                data[idx] = '\0';
                //ESP_LOGI("TASK1", "RECEIVED: %s", data);
                //data2 = data

                char *heap_copy = (char*)heap_caps_malloc(idx +1, MALLOC_CAP_8BIT);
                if (heap_copy) { 
                    memcpy(heap_copy, data, idx+1);
                    if (xQueueSend(q_lines, &heap_copy, pdMS_TO_TICKS(100)) != pdPASS) {
                    free(heap_copy);  // nikt nie odebrał – uniknij wycieku
                    }
                }

                uart_write_bytes(UART_NUM_0, "\r\n", 2);

                xTaskNotifyGive(task_2);
                vTaskDelete(NULL);

            }

            if (c == 0x08 || c == 0x7F) 
            {                 
                if (idx) { idx--; uart_write_bytes(UART_NUM_0, "\b \b", 3); }
                continue;
            }

            if (idx < sizeof(data) - 1) 
            {                
                data[idx++] = (char)c;
                uart_write_bytes(UART_NUM_0, (const char *)&c, 1); 
            }

        }
    }
    //ESP_LOGI("TASK1", "RECEVED str %s", (char*) data);
}

void RecievingFromMemory(void *parameter)
{
     for (;;) {
        // czeka w nieskończoność, aż Task1 go "obudzi"
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        // .. tu robota Task2 po zakończeniu Task1 ..
        //ESP_LOGI("TASK2", "odpalony po TASK1");
        char *s = NULL;
        xQueueReceive(q_lines, &s, portMAX_DELAY);
        ESP_LOGI("TASK2", "got: %s", s);
        free(s);

        // jeśli ma wykonać się tylko raz:
        vTaskDelete(NULL);
        // (albo znowu wrócić do czekania, jak wyżej)
    }
}

void UpdateLEDDelayandBlink(void *parameter)
{
    char item[32];
    
    while(1)
    {
        if(xQueueReceive(msg_queue2, item ,0) == pdTRUE)
        {
            Delay_to_set = atoi(item);
        }
        if(Delay_to_set > 0)
        {
            gpio_set_level(LED, 1);
            vTaskDelay(Delay_to_set/ portTICK_PERIOD_MS);
            counter++;
            gpio_set_level(LED, 0);
            vTaskDelay(Delay_to_set / portTICK_PERIOD_MS);
        }
        if(counter%100 == 0 && counter > 0)
        {
            char msg[32];
            snprintf(msg, sizeof(msg), "Blinked %d", counter);
            xQueueSend(msg_queue1,msg,10);
        }

        vTaskDelay(100);
    }
}

void RecieveStringAndSendDelay(void * parameter)
{
    char *s;
    uart_param_config(uart_num, &uart_config);
    const int uart_buffer_size = (1024*2);
    uart_driver_install(UART_NUM_0, uart_buffer_size,uart_buffer_size , 10 , &uart_queue, 0);
    char data[32];
    uint8_t rx[16];
    size_t idx = 0;
    char item[32];

    while(1)
    {
        int n = uart_read_bytes(UART_NUM_0, rx, sizeof(rx), pdMS_TO_TICKS(20));
        for (int i = 0; i < n; ++i) 
        {
            uint8_t c = rx[i];

            if (c == '\r' || c == '\n') 
            {                
                if (idx == 0) continue;                   
                data[idx] = '\0';
                xQueueSend(msg_queue2, data, 10);
                uart_write_bytes(UART_NUM_0, "\r\n", 2);
                idx = 0;
                continue;
            }

            if (c == 0x08 || c == 0x7F) 
            {                 
                if (idx) { idx--; uart_write_bytes(UART_NUM_0, "\b \b", 3); }
                continue;
            }

            if (idx < sizeof(data) - 1) 
            {                
                data[idx++] = (char)c;
                uart_write_bytes(UART_NUM_0, (const char *)&c, 1); 
            }

        }
        if(xQueueReceive(msg_queue1, item , 0) == pdTRUE)
        {
            ESP_LOGI("QUEUE", "%s", item);
        }


        vTaskDelay(100);
    }
}


extern "C" void app_main(void)
{
    //Serial.begin(9600);
    gpio_set_direction(LED, GPIO_MODE_OUTPUT);
    //part2
    //xTaskCreatePinnedToCore(toogleLED, "ToogleLED",1024,NULL,1,NULL,app_cpu);
    //xTaskCreatePinnedToCore(toogleLED2,"ToogleLED2",1024,NULL,1,NULL,app_cpu);
    //part3
    //xTaskCreatePinnedToCore(ReadingFromConsoleTask,"Task1",2360,NULL,1,&task_1,app_cpu);
    //xTaskCreatePinnedToCore(SettingDelayToLED,"Task2",1024,NULL,2,&task_2,app_cpu);
    //part4
    //xTaskCreate(RecievingFromMemory,"task2",2048,NULL,2,&task_2);
    //xTaskCreate(OptimizedReadingFromConsoleTask,"task1",2360,NULL,1,NULL);
    //part5
    //msg_queue1 = xQueueCreate(msg_queue_len, sizeof(char[32]));
    //msg_queue2 = xQueueCreate(msg_queue_len, sizeof(char[32]));
    //xTaskCreatePinnedToCore(RecieveStringAndSendDelay, "Send Delay", 2360,NULL,1,NULL,app_cpu);
    //xTaskCreatePinnedToCore(UpdateLEDDelayandBlink, "Set Delay",2360, NULL,1, NULL, app_cpu);
    //part6

    while(1)
    {
       vTaskDelay(500/portTICK_PERIOD_MS);

    }
}
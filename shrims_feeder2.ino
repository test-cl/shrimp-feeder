#include <WiFi.h>  //esp32 3.3.0
#include "RTClib.h"  //RTClib 2.1.4
#include <Adafruit_GFX.h>  //Adafruit_GFX 1.12.1
#include <Adafruit_LEDBackpack.h> //Adafruit LED Backpack 1.5.1
#include "time.h"  //esp32 5.5
#include <EEPROM.h> //esp32 3.3.0
#include "esp_task_wdt.h" //esp32 5.5

#define EEPROM_SIZE 64
#define BMenu       36
#define BEnter      39
#define BUp         34
#define BDown       35 
#define BFeed       4
#define MotorPin    32
#define soundPin    27
TaskHandle_t i2cTaskHandle = NULL;
DateTime now = DateTime(F(__DATE__), F(__TIME__));
// WiFi
const char* ssid = "ssid";
const char* password = "wifipassword";
const char* ntpServer = "pool.ntp.org";
const long gmtOffset_sec = 7 * 3600; // เวลาไทย
const int daylightOffset_sec = 0;

// RTC และ LED
RTC_DS1307 rtc;
Adafruit_AlphaNum4 alpha4 = Adafruit_AlphaNum4();

// ตัวแปรกระพริบ dot
bool showDot = true;
unsigned long lastBlink = 0;

// วันล่าสุดที่ sync แล้ว
int currentDay = 0;
int lastSyncedDay = -1;
int MENU = 0;
int onTime[24];
int pulse = 0;
int buffDis[4];
int buffShowDot[4];
int rtcAdjust = 0;
int rtcRead = 0;
int disPlay = 0;
bool motorOn = false;
bool timeNtp = false;
unsigned long motorOnMillis = 0;
unsigned long lastI2CActivity = 0;
unsigned long lastMenuActivity = 0;
const char* labelMenu[4] = {"shw","add","del","pul"};
#define I2C_TASK_TIMEOUT 5

void setup() {
  EEPROM.begin(EEPROM_SIZE);
  ReadEeprom();
  pinMode (BMenu,INPUT); pinMode (BEnter,INPUT); pinMode (BUp,INPUT); pinMode (BDown,INPUT); pinMode (MotorPin,OUTPUT);
  Serial.begin(115200);
  
  // สร้าง config struct
  esp_task_wdt_config_t wdt_config = {
    .timeout_ms = I2C_TASK_TIMEOUT * 1000UL,        // timeout เป็นมิลลิวินาที
    .idle_core_mask = 0xFFFFFFFF,                   // ใช้ได้กับทุก core
    .trigger_panic = false                          // ไม่รีเซ็ตทั้งระบบ
  };

  // เรียกใช้งาน WDT แบบใหม่
  esp_task_wdt_init(&wdt_config);
  rtcRead = 1;
  xTaskCreatePinnedToCore(i2cTask, "i2cTask", 4096, NULL, 1, &i2cTaskHandle, 1);
  xTaskCreatePinnedToCore(syncTimeNTP,"syncTimeNTP",8192,NULL,1,NULL,0);
  xTaskCreatePinnedToCore(FEEDMOTOR,"FEEDMOTOR",1024,NULL,1,NULL,1);  
  xTaskCreatePinnedToCore(monitorTask, "monitorTask", 4096, NULL, 1, NULL, 0);
  xTaskCreatePinnedToCore(beepTask,"beepTask",1024,NULL,1,NULL,1);  
}

void loop() {
  if(digitalRead(BMenu)==0) {
    delay(400);while(digitalRead(BMenu)==0) delay(100);
    lastMenuActivity = millis();
    if(MENU == 0) MENU = 1;
    buffDis[0] = ' '; buffDis[1] = labelMenu[MENU-1][0]; buffDis[2] = labelMenu[MENU-1][1]; buffDis[3] = labelMenu[MENU-1][2];
    buffShowDot[0] = 0;buffShowDot[1] = 0;buffShowDot[2] = 0;buffShowDot[3] = 0;
    disPlay = 1;
    while(digitalRead(BEnter)==1){
      if(millis() - lastMenuActivity > 60000){MENU = 0;return;}
      if(digitalRead(BMenu)==0) {
        delay(400);while(digitalRead(BMenu)==0) delay(100);
        MENU = 0;
        return;
      }else if(digitalRead(BUp)==0){
        delay(400);while(digitalRead(BUp)==0) delay(100);
        lastMenuActivity = millis();
        MENU++;
        if(MENU>4) MENU = 1;
        Serial.println(MENU);
        buffDis[0] = ' '; buffDis[1] = labelMenu[MENU-1][0]; buffDis[2] = labelMenu[MENU-1][1]; buffDis[3] = labelMenu[MENU-1][2];
        buffShowDot[0] = 0;buffShowDot[1] = 0;buffShowDot[2] = 0;buffShowDot[3] = 0;
        disPlay = 1;
      }
      else if(digitalRead(BDown)==0){
        delay(400);while(digitalRead(BDown)==0) delay(100);
        lastMenuActivity = millis();
        MENU--;
        if(MENU<1) MENU = 4;
        Serial.println(MENU);
        buffDis[0] = ' '; buffDis[1] = labelMenu[MENU-1][0]; buffDis[2] = labelMenu[MENU-1][1]; buffDis[3] = labelMenu[MENU-1][2];
        buffShowDot[0] = 0;buffShowDot[1] = 0;buffShowDot[2] = 0;buffShowDot[3] = 0;
        disPlay = 1;
      }
    }
  }
  delay(400);while(digitalRead(BEnter)==0) delay(100);   
  if(MENU == 0)    idelMode();
  else if(MENU==1) ShowMode();
  else if(MENU==2) AddMode();
  else if(MENU==3) DeleteMode();
  else if(MENU==4) PulseMode();
}

void showTime(int hour,int min,int sec){
  int h1 = hour / 10;
  int h2 = hour % 10;
  int m1 = min / 10;
  int m2 = min % 10;
  int showDot = (sec+1) % 2;
  //alpha4.clear();
  buffDis[0] = '0' + h1;
  buffDis[1] = '0' + h2;
  buffDis[2] = '0' + m1;
  buffDis[3] = '0' + m2;
  buffShowDot[0] = 0;buffShowDot[1] = showDot;buffShowDot[2] = 0;buffShowDot[3] = 0;
  disPlay = 1;
}

void idelMode(){
  while(digitalRead(BMenu)==1){ 
    if(timeNtp == false) rtcRead = 1;
    showTime(now.hour(),now.minute(),now.second());
    Serial.printf("%02d/%02d/%04d %02d:%02d:%02d",
                now.day(), now.month(), now.year(),
                now.hour(), now.minute(), now.second());
    if(timeNtp == false)  Serial.println(" On RTC");
    else                  Serial.println(" On NTP");
    delay(1000);
  }
}

void ShowMode(){
  int i = 0;
  lastMenuActivity = millis();
  while(!onTime[i]==1){
    i++;
    if(i>23){
      buffDis[0] = ' '; buffDis[1] = 'n'; buffDis[2] = 'u'; buffDis[3] = 'l';
      buffShowDot[0] = 0;buffShowDot[1] = 0;buffShowDot[2] = 0;buffShowDot[3] = 0;
      disPlay = 1;
      while(digitalRead(BMenu)==1){
        if(millis() - lastMenuActivity > 60000){MENU = 0;return;}
      } return;  
    } 
  }
  while(1){
    showTime(i,0,1);
    while(digitalRead(BUp)==1 && digitalRead(BDown)==1  && digitalRead(BMenu)==1){
      if(millis() - lastMenuActivity > 60000){MENU = 0;return;}
    }
    if(digitalRead(BMenu)==0) return;
    else if(digitalRead(BUp)==0){
      delay(400);while(digitalRead(BUp)==0) delay(100);   
      lastMenuActivity = millis();
      do{
        i++;
        if(i>23) i = 0;
      }
      while(!onTime[i]==1);
      
    }
    else if(digitalRead(BDown)==0){
      delay(400);while(digitalRead(BDown)==0) delay(100); 
      lastMenuActivity = millis();
      do{
        i--;
        if(i<0) i = 23;
      }
      while(!onTime[i]==1);    
    }
  }
}


void AddMode(){
  int i = 0, flag;
  lastMenuActivity = millis();
  while((!onTime[i]==0) && i<24) i++;
  while(1){
    if( i > 23){
      buffDis[0] = ' '; buffDis[1] = 'n'; buffDis[2] = 'u'; buffDis[3] = 'l';
      buffShowDot[0] = 0;buffShowDot[1] = 0;buffShowDot[2] = 0;buffShowDot[3] = 0;
      disPlay = 1;
    }
    else showTime(i,0,1);
    while(digitalRead(BUp)==1 && digitalRead(BDown)==1 && digitalRead(BEnter)==1 && digitalRead(BMenu)==1){
      if(millis() - lastMenuActivity > 60000){MENU = 0;return;}
    }
    if(digitalRead(BMenu)==0) return;
    else if(digitalRead(BEnter)==0){
      delay(400); while(digitalRead(BEnter)==0) delay(100); 
      lastMenuActivity = millis();
      onTime[i]=1;
      EEPROM.write(i, 1);
      EEPROM.commit();  
      buffDis[0] = '-'; buffDis[1] = '-'; buffDis[2] = '-'; buffDis[3] = '-';
      buffShowDot[0] = 0;buffShowDot[1] = 0;buffShowDot[2] = 0;buffShowDot[3] = 0;
      disPlay = 1;
      delay(1000);
      flag = i; 
      do{
        i++;
        if(i>23) i = 0;
        if(flag == i){ i = 24;}
      }while((!onTime[i]==0) && i<24);
    }
    else if(digitalRead(BUp)==0){
      delay(400); while(digitalRead(BUp)==0) delay(100); 
      lastMenuActivity = millis();
      flag = i; 
      do{
        i++;
        if(i>23) i = 0;
      }while((!onTime[i]==0) && i<24);
    }
    else if(digitalRead(BDown)==0){
      delay(400); while(digitalRead(BDown)==0) delay(100); 
      lastMenuActivity = millis();
      flag = i; 
      do{
        i--;
        if(i<0) i = 23;
        if(flag == i){ i = 24;}
      }while((!onTime[i]==0) && i<24);
    }
  }
}

void DeleteMode(){
  int i = 0, flag;
  lastMenuActivity = millis();
  while((!onTime[i]==1) && (i<24))  i++;
  while(1){
    if( i > 23){
      buffDis[0] = ' '; buffDis[1] = 'n'; buffDis[2] = 'u'; buffDis[3] = 'l';
      buffShowDot[0] = 0;buffShowDot[1] = 0;buffShowDot[2] = 0;buffShowDot[3] = 0;
      disPlay = 1;
    }
    else showTime(i,0,1);
    while(digitalRead(BUp)==1 && digitalRead(BDown)==1 && digitalRead(BEnter)==1 && digitalRead(BMenu)==1){
      if(millis() - lastMenuActivity > 60000){MENU = 0;return;}
    }
    if(digitalRead(BMenu)==0) return;
    else if(digitalRead(BEnter)==0){
      delay(400); while(digitalRead(BEnter)==0) delay(100); 
      lastMenuActivity = millis();
      onTime[i]=0;
      EEPROM.write(i, 0);
      EEPROM.commit(); 
      buffDis[0] = '-'; buffDis[1] = '-'; buffDis[2] = '-'; buffDis[3] = '-';
      buffShowDot[0] = 0;buffShowDot[1] = 0;buffShowDot[2] = 0;buffShowDot[3] = 0;
      disPlay = 1;
      delay(1000);
      flag = i;   
      do{
        i++;
        if(i>23) i = 0;
        if(flag == i){ i = 24;}
      }while((!onTime[i]==1) && i<24);
    }else if(digitalRead(BDown)==0){
      delay(400); while(digitalRead(BDown)==0) delay(100); 
      lastMenuActivity = millis();
      flag = i; 
      do{
        i++;
        if(i>23) i = 0;
        if(flag == i){ i = 24;}
      }while((!onTime[i]==1) && i<24);
    }else if(digitalRead(BUp)==0){
      delay(400); while(digitalRead(BUp)==0) delay(100); 
      lastMenuActivity = millis();
      flag = i; 
      do{
        i--;
        if(i<0) i = 23;
        if(flag == i){ i = 24;}
      }while((!onTime[i]==1) && i<24);
    }
  }
}

void PulseMode(){    
  lastMenuActivity = millis();
  while(1){
    buffDis[0] = ' ' ;
    buffDis[1] = ' ' ;
    buffDis[2] = '0' + pulse/10;
    buffDis[3] = '0' + pulse%10;
    buffShowDot[0] = 0;buffShowDot[1] = 0;buffShowDot[2] = 0;buffShowDot[3] = 0;
    disPlay = 1;
    while(digitalRead(BUp)==1 && digitalRead(BDown)==1 && digitalRead(BEnter)==1 && digitalRead(BMenu)==1){
      if(millis() - lastMenuActivity > 60000){MENU = 0;return;}
    }
    if(digitalRead(BMenu)==0) return;
    else if(digitalRead(BEnter)==0){
      delay(400); while(digitalRead(BEnter)==0) delay(100); 
      lastMenuActivity = millis();
      EEPROM.write(24,pulse);
      EEPROM.commit();    
      buffDis[0] = '-'; buffDis[1] = '-'; buffDis[2] = '-'; buffDis[3] = '-';
      buffShowDot[0] = 0;buffShowDot[1] = 0;buffShowDot[2] = 0;buffShowDot[3] = 0;
      disPlay = 1;
      delay(1000);
    }else if(digitalRead(BUp)==0){
      delay(400); /*while(digitalRead(BUp)==0) delay(100); */
      lastMenuActivity = millis();
        pulse++;
        if(pulse>99) pulse = 0;       
    }else if(digitalRead(BDown)==0){
      delay(400); /*while(digitalRead(BDown)==0) delay(100); */
      lastMenuActivity = millis();
      pulse--;
      if(pulse<0) pulse = 99;
    }    
  }
}

void ReadEeprom(){
  for(int i=0; i<=23; i++){
    onTime[i] = EEPROM.read(i);
    if(onTime[i] != 1 && onTime[i] != 0) onTime[i] = 0;
  }
  pulse = EEPROM.read(24);
  if(pulse<0 || pulse>99) pulse = 0;
}

void FEEDMOTOR(void *pvParameters){
  pinMode (BFeed,INPUT_PULLUP);
  vTaskDelay(1000/ portTICK_PERIOD_MS);
  while(1){
    if(!motorOn){
      if((onTime[now.hour()]&&(now.minute()==0)&&(now.second()==0)) || digitalRead(BFeed) == LOW){
        vTaskDelay(400/ portTICK_PERIOD_MS);
        digitalWrite(MotorPin,HIGH);
        motorOn = true;
        motorOnMillis = millis();
        Serial.println("Motor ON");
      }
    }else{
      if(millis() - motorOnMillis > (pulse*1000UL)){
        digitalWrite(MotorPin,LOW);
        motorOn = false;
        Serial.println("Motor OFF");
      }
    }
  }
} 

void syncTimeNTP(void *pvParameters) {
  while(1){
    if (WiFi.status() == WL_CONNECTED) {
     // Serial.println("Connect wifi Success");
      configTime(gmtOffset_sec, daylightOffset_sec, ntpServer);
      struct tm timeinfo;
      if (getLocalTime(&timeinfo, 5000)) {
        now = DateTime(
              timeinfo.tm_year + 1900,
              timeinfo.tm_mon + 1,
              timeinfo.tm_mday,
              timeinfo.tm_hour,
              timeinfo.tm_min,
              timeinfo.tm_sec
        );
        timeNtp = true;
        if(currentDay != now.day()){
          rtcAdjust = 1;
          currentDay = now.day();
          Serial.print("Set Time Success");
        }
      }else timeNtp = false;
    }else{
      timeNtp = false;
    //  Serial.println("Connect wifi fail.");
      WiFi.begin(ssid, password);
      int retry = 0;
    //  Serial.print("Connecting");
      while (WiFi.status() != WL_CONNECTED && retry < 20) {
        vTaskDelay(500/ portTICK_PERIOD_MS);
        retry++;
   //     Serial.print(".");
      }//Serial.println();
    } 
    vTaskDelay(500/ portTICK_PERIOD_MS);
  }
}

void i2cTask(void *pvParameters) {
  esp_task_wdt_add(NULL);  // ผูก task นี้กับ watchdog
  Wire.begin();
  Wire.setClock(100000);
  // RTC
  if (!rtc.begin()) {
    Serial.println("Couldn't find RTC");
    while(1) ;
  }

  if (!rtc.isrunning()) {
    Serial.println("RTC is NOT running, setting time to build time.");
    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));  // ใช้เวลา compile
  }
  alpha4.begin(0x70);

  while(1){
    if(rtcAdjust){
      rtc.adjust(now); 
      rtcAdjust = 0;
    }
    if(rtcRead){
      now = rtc.now(); 
      rtcRead = 0;
    }
    if(disPlay){
      alpha4.writeDigitAscii(0, buffDis[0],buffShowDot[0]);
      alpha4.writeDigitAscii(1, buffDis[1],buffShowDot[1]);  // dot ตรงหลักหน่วยของชั่วโมง
      alpha4.writeDigitAscii(2, buffDis[2],buffShowDot[2]);
      alpha4.writeDigitAscii(3, buffDis[3],buffShowDot[3]);
      alpha4.writeDisplay(); 
      disPlay = 0;
      buffShowDot[0] = 0;buffShowDot[1] = 0;buffShowDot[2] = 0;buffShowDot[3] = 0;
    }
    esp_task_wdt_reset();  // ยังทำงานอยู่
    lastI2CActivity = millis();
    delay(100);
  }
}

void monitorTask(void *pv) {
  const unsigned long timeoutMs = I2C_TASK_TIMEOUT * 1000UL;

  while (true) {
    if (millis() - lastI2CActivity > timeoutMs) {
      Serial.println("I2C task timeout! Restarting task...");
      Wire.end();
      Wire.begin();
      Wire.setClock(100000);
      // ลบ task เก่า
      if (i2cTaskHandle != NULL) {
        vTaskDelete(i2cTaskHandle);
        i2cTaskHandle = NULL;
      }

      // สร้างใหม่
      xTaskCreatePinnedToCore(i2cTask, "i2cTask", 4096, NULL, 1, &i2cTaskHandle, 1);

      lastI2CActivity = millis();  // reset counter
    }
    vTaskDelay(1000 / portTICK_PERIOD_MS);
  }
}

void beepTask(void *pv) {
  pinMode(soundPin,OUTPUT);

  while (true) {
    if ((digitalRead(BEnter)==0) || (digitalRead(BMenu)==0) || (digitalRead(BUp)==0) || (digitalRead(BDown)==0) || digitalRead(BFeed) == 0 ) {
      digitalWrite(soundPin,HIGH);
      vTaskDelay(100 / portTICK_PERIOD_MS);
      digitalWrite(soundPin,LOW);
      while((digitalRead(BEnter)==0) || (digitalRead(BMenu)==0) || (digitalRead(BUp)==0) || (digitalRead(BDown)==0) || digitalRead(BFeed) == 0 ) vTaskDelay(100 / portTICK_PERIOD_MS);
    }
  }
}

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { extractFunction, runCpp } = require('./host_cpp');
const root = path.join(__dirname, '../sms_forwarder_esp32s3_sim7670g/src');
const read = name => fs.readFileSync(path.join(root, name), 'utf8');
const web = read('web_server.cpp');
for (const [method, handler] of [['POST', 'handleStartSdCheck'], ['GET', 'handleGetSdCheck']]) {
  assert.ok(web.includes(`server.on("/api/debug/sd", HTTP_${method}, AUTH_WRAP(${handler}));`));
}
const source = read('sd_card_check.cpp').replace(/^#include .*$/gm, '');
const pins = read('sim7670g_manager.h').match(/^#define (?:SDMMC_(?:CLK|CMD|DATA)|SD_CD_PIN)\s+\d+/gm).join('\n');
runCpp(String.raw`
#include <cassert>
#include <climits>
#include <cstring>
#include <iostream>
#include <memory>
#include <new>
#include <Arduino.h>
#include <ArduinoJson.h>
#include "${path.join(root, 'input_validation.h')}"
#include "${path.join(root, 'sd_card_check.h')}"
${pins}

using esp_err_t = int;
using gpio_num_t = int;
enum { GPIO_NUM_NC=-1, ESP_OK, ESP_FAIL, ESP_TIMEOUT, ESP_ERR_NO_MEM, INPUT, INPUT_PULLUP };
enum { SDMMC_HOST_FLAG_1BIT=1, SDMMC_HOST_FLAG_4BIT=2, SDMMC_HOST_FLAG_8BIT=4,
       SDMMC_HOST_FLAG_DDR=8, SDMMC_HOST_FLAG_DEINIT_ARG=16, SDMMC_FREQ_PROBING=400,
       SDMMC_SLOT_FLAG_INTERNAL_PULLUP=1 };
struct sdmmc_host_t { int flags=31, max_freq_khz=20000, slot=1; };
struct sdmmc_slot_config_t { int width=4, clk=14,cmd=15,d0=2,d1=4,d2=12,d3=13,d4=33,d5=34,d6=35,d7=36,cd=-1,wp=-1,flags=0; };
#define SDMMC_HOST_DEFAULT() sdmmc_host_t{}
#define SDMMC_SLOT_CONFIG_DEFAULT() sdmmc_slot_config_t{}
using BYTE = unsigned char;
using TCHAR = char;
enum FRESULT { FR_OK, FR_DISK_ERR, FR_INT_ERR, FR_NOT_READY, FR_NO_FILESYSTEM=13, FR_NOT_ENOUGH_CORE=17 };
bool noVolumeMemory=false;
struct FATFS {
  static void* operator new(size_t n, const std::nothrow_t&) noexcept { return noVolumeMemory ? nullptr : ::operator new(n, std::nothrow); }
  static void operator delete(void* p) { ::operator delete(p); }
};
struct sdmmc_card_t { struct { int capacity=0, sector_size=512; } csd; };
int sectors=32*1024*1024, hostError=ESP_OK, slotError=ESP_OK, cardError=ESP_OK, driveError=ESP_OK, deinitError=ESP_OK;
FRESULT mountError=FR_OK, unmountError=FR_OK;
int probes=0, mounts=0, unmounts=0, mode=INPUT;
bool host=false, disk=false;
FATFS* linked=nullptr;
const char* esp_err_to_name(int code) {
  return code==ESP_TIMEOUT ? "ESP_ERR_TIMEOUT" : code==ESP_ERR_NO_MEM ? "ESP_ERR_NO_MEM" : "ESP_FAIL";
}
std::vector<std::string> logs;
void logFailure(const char* stage, const char* name, int fr=-1) {
  logs.push_back(std::string(stage) + ": " + name + (fr < 0 ? "" : " (" + std::to_string(fr) + ")"));
}
#define LOGW(tag,key,...) logFailure(__VA_ARGS__)
void pinMode(int pin, int m) { assert(pin==46 && m!=mode); mode=m; }
int sdmmc_host_init() { ++probes; assert(!host && !disk && !linked && mode==INPUT_PULLUP); host=!hostError; return hostError; }
int sdmmc_host_init_slot(int slot, sdmmc_slot_config_t* s) {
  assert(host && slot==1);
  assert(s->width==1 && s->clk==5 && s->cmd==4 && s->d0==6 && s->flags==SDMMC_SLOT_FLAG_INTERNAL_PULLUP);
  for (auto pin : {s->d1,s->d2,s->d3,s->d4,s->d5,s->d6,s->d7,s->cd,s->wp}) assert(pin==GPIO_NUM_NC);
  return slotError;
}
int sdmmc_card_init(sdmmc_host_t* h, sdmmc_card_t* card) {
  assert(host && !slotError && h->flags==(SDMMC_HOST_FLAG_DEINIT_ARG|SDMMC_HOST_FLAG_1BIT) && h->max_freq_khz==400);
  card->csd.capacity=sectors; return cardError;
}
int ff_diskio_get_drive(BYTE* d) { assert(host && !cardError && !disk); *d=1; return driveError; }
void ff_diskio_register_sdmmc(BYTE d, sdmmc_card_t* c) { assert(!disk && !driveError && c->csd.capacity==sectors && d==1); disk=true; }
void ff_diskio_unregister(BYTE d) { assert(disk && !linked && d==1); disk=false; }
FRESULT f_mount(FATFS* fs, const TCHAR* path, BYTE immediate) {
  assert(disk && !strcmp(path,"1:"));
  if (fs) { assert(!linked && immediate); ++mounts; linked=fs; return mountError; }
  assert(linked && !immediate); ++unmounts;
  if (!unmountError) linked=nullptr;
  return unmountError;
}
int sdmmc_host_deinit_slot(int slot) { assert(host && slot==1 && !linked && !disk); host=deinitError!=ESP_OK; return deinitError; }

using portMUX_TYPE=int;
#define portMUX_INITIALIZER_UNLOCKED 0
void portENTER_CRITICAL(int* l) { assert(!*l); ++*l; }
void portEXIT_CRITICAL(int* l) { assert(*l==1); --*l; }
constexpr int pdPASS=1;
int xPortGetCoreID() { return 1; }
void (*worker)(void*)=nullptr;
bool canStart=true;
int xTaskCreatePinnedToCore(void(*f)(void*),const char*,int,void*,int,void*,int core) {
  assert(!worker && core==1); if (!canStart) return 0;
  worker=f; return pdPASS;
}
void vTaskDelete(void*) { assert(worker); worker=nullptr; }
${source}

void touchActivity() {}
const char* i18nGet(const char* k) { return k; }
struct {
  int code=0; String id;
  DynamicJsonDocument body{512};
  String arg(const char*) { return id; }
  void send(int c,const char*,const String& s) { code=c; assert(!deserializeJson(body,s)); }
} server;
template<class T> void sendJsonDocument(int c,const T& d) { server.code=c; server.body.set(d); }
${['static String jsonError(', 'static void sendRangeError(', 'static bool readRequiredId(',
   'void handleStartSdCheck()', 'void handleGetSdCheck()'].map(k => extractFunction(web,k)).join('\n')}
int start() {
  handleStartSdCheck(); assert(server.code==202 && server.body["complete"]==false && worker);
  return server.body["id"].as<int>();
}
void get(int id) { server.id=String(id); handleGetSdCheck(); }
int main() {
  server.id="bad"; handleGetSdCheck(); assert(server.code==400);
  get(1); assert(server.code==404 && !probes && !worker);
  canStart=false; handleStartSdCheck(); assert(server.code==503 && !worker && mode==INPUT);
  canStart=true; int id=start(); get(id); assert(server.code==200 && server.body["complete"]==false && !probes);
  handleStartSdCheck(); assert(server.code==409 && !probes);
  worker(nullptr); get(id); assert(server.body["status"]=="ok" && server.body["complete"]==true);
  assert(server.body["capacityBytes"].as<uint64_t>()==(16ULL<<30) && !host && mode==INPUT && unmounts==1);
  canStart=false; handleStartSdCheck(); assert(server.code==503); get(id); assert(server.body["status"]=="ok");
  canStart=true;
  auto failureCheck = [&](const char* stage, const char* error, int fr=-1) {
    int next=start(); get(id); assert(server.code==404); id=next; worker(nullptr); get(id);
    assert(server.body["status"]=="mount_failed" && !server.body.containsKey("capacityBytes"));
    assert(server.body["stage"]==stage && server.body["driverError"]==error && server.body["fatResult"].as<int>()==(fr<0 ? 0 : fr));
    assert(server.body.containsKey("fatResult")== (fr>=0));
    assert(logs.back()==std::string(stage)+": "+error+(fr<0 ? "" : " ("+std::to_string(fr)+")"));
    assert(!host && !disk && !linked && mode==INPUT);
  };
  hostError=ESP_FAIL; failureCheck("host_init","ESP_FAIL"); hostError=ESP_OK;
  slotError=ESP_FAIL; failureCheck("slot_init","ESP_FAIL"); slotError=ESP_OK;
  for (int failure : {ESP_TIMEOUT,ESP_FAIL}) {
    cardError=failure; failureCheck("card_init",esp_err_to_name(failure));
  }
  cardError=ESP_OK; driveError=ESP_ERR_NO_MEM; failureCheck("fat_setup","ESP_ERR_NO_MEM"); driveError=ESP_OK;
  noVolumeMemory=true; failureCheck("fat_setup","ESP_ERR_NO_MEM"); noVolumeMemory=false;
  assert(mounts==1 && unmounts==1);
  mountError=FR_NO_FILESYSTEM; failureCheck("fat_mount","FR_NO_FILESYSTEM",13);
  mountError=FR_DISK_ERR; failureCheck("fat_mount","FR_DISK_ERR",1);
  mountError=FR_OK; sectors=2048; id=start(); worker(nullptr); get(id);
  assert(server.body["status"]=="ok" && server.body["capacityBytes"]==(1<<20) && !server.body.containsKey("stage"));
  // Unknown release state freezes further requests, even if the mount itself failed.
  deinitError=ESP_FAIL; id=start(); worker(nullptr); get(id);
  assert(server.body["status"]=="unmount_failed" && server.body["stage"]=="host_deinit" && host && !disk);
  handleStartSdCheck(); assert(server.code==503 && !worker);
  latest={}; host=false; deinitError=ESP_OK; // simulated reboot
  mountError=FR_NO_FILESYSTEM; unmountError=FR_INT_ERR; id=start(); worker(nullptr); get(id);
  assert(server.body["status"]=="unmount_failed" && server.body["stage"]=="fat_unmount" && server.body["fatResult"]==2);
  assert(!server.body.containsKey("capacityBytes") && linked && disk && host && unmounts==mounts);
  handleStartSdCheck(); assert(server.code==503 && !worker && mode==INPUT);
  std::cout << "Read-only V1 SD diagnostics, task admission, cleanup, API and card replacement passed.\n";
}
`, ['-DARDUINOJSON_HEADER="' + process.env.ARDUINOJSON_HEADER + '"']);

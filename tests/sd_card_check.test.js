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
#include <Arduino.h>
#include <ArduinoJson.h>
#include "${path.join(root, 'input_validation.h')}"
#include "${path.join(root, 'sd_card_check.h')}"
${pins}

using esp_err_t = int;
using gpio_num_t = int;
enum { GPIO_NUM_NC=-1, ESP_OK, ESP_FAIL, ESP_TIMEOUT, INPUT, INPUT_PULLUP };
enum { SDMMC_HOST_FLAG_1BIT=1, SDMMC_HOST_FLAG_4BIT=2, SDMMC_HOST_FLAG_8BIT=4,
       SDMMC_HOST_FLAG_DDR=8, SDMMC_HOST_FLAG_DEINIT_ARG=16, SDMMC_FREQ_PROBING=400,
       SDMMC_SLOT_FLAG_INTERNAL_PULLUP=1 };
struct sdmmc_host_t { int flags=31, max_freq_khz=20000; };
struct sdmmc_slot_config_t { int width=4, clk=14,cmd=15,d0=2,d1=4,d2=12,d3=13,d4=33,d5=34,d6=35,d7=36,cd=-1,wp=-1,flags=0; };
#define SDMMC_HOST_DEFAULT() sdmmc_host_t{}
#define SDMMC_SLOT_CONFIG_DEFAULT() sdmmc_slot_config_t{}
struct esp_vfs_fat_sdmmc_mount_config_t { bool format_if_mount_failed; int max_files; };
struct sdmmc_card_t { struct { int capacity=32*1024*1024, sector_size=512; } csd; } card;
int mountError=ESP_OK, unmountError=ESP_OK, probes=0, releases=0, mode=INPUT;
bool mounted=false;
const char* esp_err_to_name(int code) { return code==ESP_TIMEOUT ? "ESP_ERR_TIMEOUT" : "ESP_FAIL"; }
void pinMode(int pin, int m) { assert(pin==46 && m!=mode); mode=m; }
int esp_vfs_fat_sdmmc_mount(const char* path, sdmmc_host_t* h, sdmmc_slot_config_t* s,
                            esp_vfs_fat_sdmmc_mount_config_t* c, sdmmc_card_t** out) {
  ++probes; assert(!mounted && mode==INPUT_PULLUP && !strcmp(path,"/sdcheck"));
  assert(!c->format_if_mount_failed && c->max_files==1);
  assert(h->flags==(SDMMC_HOST_FLAG_DEINIT_ARG|SDMMC_HOST_FLAG_1BIT) && h->max_freq_khz==400);
  assert(s->width==1 && s->clk==5 && s->cmd==4 && s->d0==6 && s->flags==SDMMC_SLOT_FLAG_INTERNAL_PULLUP);
  for (auto pin : {s->d1,s->d2,s->d3,s->d4,s->d5,s->d6,s->d7,s->cd,s->wp}) assert(pin==GPIO_NUM_NC);
  if (mountError==ESP_OK) { *out=&card; mounted=true; }
  return mountError;
}
int esp_vfs_fat_sdcard_unmount(const char* path, sdmmc_card_t* c) {
  assert(mounted && c==&card && !strcmp(path,"/sdcheck")); ++releases;
  if (!unmountError) mounted=false;
  return unmountError;
}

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
  assert(server.body["capacityBytes"].as<uint64_t>()==(16ULL<<30) && !mounted && mode==INPUT && releases==1);
  canStart=false; handleStartSdCheck(); assert(server.code==503); get(id); assert(server.body["status"]=="ok");
  canStart=true;
  for (int failure : {ESP_TIMEOUT,ESP_FAIL}) {  // Missing card and unreadable FAT: never guess which from a failed mount.
    mountError=failure; int next=start(); get(id); assert(server.code==404); id=next;
    worker(nullptr); get(id); assert(server.body["status"]=="mount_failed" && !server.body.containsKey("capacityBytes"));
    assert(server.body["driverError"]==esp_err_to_name(failure) && !mounted && releases==1 && mode==INPUT);
  }
  mountError=ESP_OK; card.csd.capacity=2048; id=start(); worker(nullptr); get(id);
  assert(server.body["status"]=="ok" && server.body["capacityBytes"]==(1<<20) && releases==2);
  unmountError=ESP_FAIL; id=start(); worker(nullptr); get(id);
  assert(server.body["status"]=="unmount_failed" && !server.body.containsKey("capacityBytes") && releases==3);
  handleStartSdCheck(); assert(server.code==503 && !worker && probes==5 && mode==INPUT);
  std::cout << "Read-only V1 SD diagnostics, task admission, cleanup, API and card replacement passed.\n";
}
`, ['-DARDUINOJSON_HEADER="' + process.env.ARDUINOJSON_HEADER + '"']);

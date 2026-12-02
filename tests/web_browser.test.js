const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { chromium } = require('playwright');

const source = fs.readFileSync(path.join(__dirname, '../sms_forwarder_esp32s3_sim7670g/src/web_pages_full.h'), 'utf8');
const html = source.match(/R"rawliteral\(([\s\S]*?)\)rawliteral";/)[1];
const config = {
  lang: 'en', wifi: { ssid: 'Test Network', hasPassword: true },
  bark: { enabled: true, hasKey: true, hasUrl: true },
  serverChan: { enabled: true, hasKey: true, hasUrl: true },
  telegram: { enabled: true, hasToken: true, hasChatId: true, hasUrl: true },
  dingtalk: { enabled: true, hasWebhook: true }, feishu: { enabled: true, hasWebhook: true },
  custom: { enabled: true, hasKey: true, hasUrl: true },
  reporting: { reportHour: 0 }, sleep: { mode: 0 }, network: { dataPolicy: 0, hasApnUser: true, hasApnPass: true },
  tls: { privateCaHost: '', handshakeTimeoutSeconds: 20 }, watchdog: { timeout: 65 },
  webAuth: { enabled: true, username: 'admin', hasPassword: true },
};

async function checkCellularDashboard(page) {
  const status = { network: 'Connected', isRoaming: true, dataPolicy: 1, dataActivationAllowed: true,
    dataAttached: true, dataAttachmentKnown: true, dataContextActive: false, wifiConnected: true };
  await page.route('**/api/status', route => route.fulfill({ json: status }));
  await page.route('**/api/statistics', route => route.fulfill({ status: 503, json: { success: false } }));
  await page.locator('[data-page="dashboard"]').click();
  await page.waitForFunction(() => document.getElementById('dataStatus').textContent === 'Inactive');
  assert.equal(await page.locator('#dataPolicyState').innerText(), 'Yes');
  assert.equal(await page.locator('#dataAttachment').innerText(), 'Yes');
  assert.equal(await page.locator('#wifiStatus').innerText(), 'Connected');
  await page.waitForFunction(() => document.getElementById('smsReceived').textContent === 'Unknown');
  Object.assign(status, { dataActivationAllowed: false, dataContextActive: true });
  await page.evaluate(() => loadDashboard());
  await page.waitForFunction(() => document.getElementById('dataPolicyState').textContent === 'No');
  assert.equal(await page.locator('#dataStatus').innerText(), 'Active'); // policy is not observed state
  Object.assign(status, { dataActivationAllowed: true, dataContextActive: null, dataAttachmentKnown: false });
  await page.locator('#lang-zh').click();
  await page.evaluate(() => loadDashboard());
  await page.waitForFunction(() => document.getElementById('dataStatus').textContent === '未知');
  assert.equal(await page.locator('#dataPolicyState').innerText(), '是');
  assert.equal(await page.locator('#dataAttachment').innerText(), '未知');
  await page.locator('#lang-en').click();
}

async function checkSdCardUi(page) {
  let submissions = 0, polls = 0, hold;
  const firstPost = new Promise(resolve => { hold = resolve; });
  let result = { status: 'ok', capacityBytes: 64 * 2 ** 30 };
  await page.route(/\/api\/debug\/sd(?:\?|$)/, async route => {
    if (route.request().method() === 'POST') {
      ++submissions;
      await firstPost;
      return route.fulfill({ status: 202, json: { id: submissions, complete: false } });
    }
    assert.equal(new URL(route.request().url()).searchParams.get('id'), String(submissions));
    ++polls;
    return route.fulfill({ json: polls === 1 ? { id: submissions, complete: false }
      : { id: submissions, complete: true, ...result } });
  });
  await page.locator('[data-page="debug"]').click();
  const button = page.locator('#sdCheckBtn'), feedback = page.locator('#sdCheckResult');
  assert.match(await feedback.innerText(), /Insert a card/);
  assert.equal(submissions, 0); // Opening Debug must not touch the card.
  const started = page.waitForRequest(r => r.url().endsWith('/api/debug/sd'));
  await button.click(); await started;
  assert.equal(await button.isDisabled(), true);
  assert.match(await feedback.innerText(), /Do not remove/);
  await page.evaluate(() => checkSdCard()); // no duplicate request in the same tab
  hold();
  await page.waitForFunction(() => !document.getElementById('sdCheckBtn').disabled);
  assert.equal(submissions, 1); assert.equal(polls, 2);
  assert.match(await feedback.innerText(), /unmounted successfully.*64\.00 GiB/);

  await page.locator('#lang-zh').click();
  assert.match(await feedback.innerText(), /已成功挂载并卸载.*64\.00 GiB/);
  assert.equal(submissions, 1);
  result = { status: 'mount_failed', driverError: 'ESP_ERR_TIMEOUT' };
  await page.evaluate(() => checkSdCard());
  assert.match(await feedback.innerText(), /无法挂载.*ESP_ERR_TIMEOUT/);
  assert.doesNotMatch(await feedback.innerText(), /GiB|MiB/);
  await page.locator('#lang-en').click();
  assert.match(await feedback.innerText(), /Could not mount/);
  result = { status: 'mount_failed', stage: 'fat_mount', driverError: 'FR_NO_FILESYSTEM', fatResult: 13 };
  await page.evaluate(() => checkSdCard());
  assert.match(await feedback.innerText(), /Card identified.*fat_mount: FR_NO_FILESYSTEM \(13\)/);
  await page.locator('#lang-zh').click();
  assert.match(await feedback.innerText(), /已识别到卡.*先备份.*FR_NO_FILESYSTEM/);
  result = { status: 'mount_failed', stage: 'card_init', driverError: 'ESP_FAIL' };
  await page.evaluate(() => checkSdCard());
  assert.match(await feedback.innerText(), /还没检查到文件系统.*card_init: ESP_FAIL/);
  assert.doesNotMatch(await feedback.innerText(), /FR_NO_FILESYSTEM|GiB/);
  await page.locator('#lang-en').click();
  result = { status: 'unmount_failed', driverError: 'ESP_FAIL' };
  await page.evaluate(() => checkSdCard());
  assert.match(await feedback.innerText(), /Power off.*ESP_FAIL/);
  result = { id: 1, status: 'ok', capacityBytes: 123 }; // old result must not appear as success
  await page.evaluate(() => checkSdCard());
  assert.match(await feedback.innerText(), /Invalid response/);
  assert.equal(await button.isDisabled(), false);
}

async function checkDebugAndLogs(page, dialogs) {
  let submissions = 0, polls = 0;
  await page.route(/\/api\/debug\/time\?/, async route => {
    const url = new URL(route.request().url());
    if (route.request().method() === 'POST') {
      assert.equal(url.searchParams.get('async'), '1');
      ++submissions;
      return route.fulfill({ status: 202, json: { id: 17, complete: false } });
    }
    assert.equal(url.searchParams.get('id'), '17');
    ++polls;
    await route.fulfill({ json: polls === 1 ? { id: 17, complete: false }
      : { id: submissions === 2 ? 18 : 17, complete: true, success: true, source: 'modem' } });
  });
  await page.locator('[data-page="debug"]').click();
  await page.locator('#timeSyncBtn').click();
  assert.equal(await page.locator('#timeSyncBtn').isDisabled(), true);
  await page.evaluate(() => syncTimeNow());
  await page.waitForFunction(() => !document.getElementById('timeSyncBtn').disabled);
  assert.equal(submissions, 1);
  assert.equal(polls, 2);
  assert.equal(dialogs.at(-1), 'Time sync ok (Modem time)');
  await page.evaluate(() => syncTimeNow());
  assert.match(dialogs.at(-1), /Invalid response/);

  const atReplies = [
    { status: 409, json: { success: false, error: 'modem_job_busy' } },
    { json: { success: true } },
    { status: 202, json: { success: true, queued: true, jobId: 7 } },
  ];
  await page.route('**/api/debug/at', route => route.fulfill(atReplies.shift()));
  await page.route('**/api/debug/at/status?*', route =>
    route.fulfill({ json: { jobId: 7, success: true, complete: true, response: 'OK' } }));
  for (const error of [/modem_job_busy/, /Invalid response/]) {
    await page.evaluate(() => sendATCommand());
    const feedback = await page.locator('#atResponse').innerText();
    assert.match(feedback, error);
    assert.doesNotMatch(feedback, /\bOK\b/);
  }
  await page.locator('[onclick="sendATCommand()"]').click();
  await page.waitForFunction(() => document.getElementById('atResponse').textContent.includes('OK'));

  const offsets = [];
  const olderPages = [
    { error: '<b>read failed</b>' },
    { offset: 1, logs: [], hasMore: true },
    { offset: 0, logs: [{ message: 'wrong page' }], hasMore: true },
    { offset: 1, logs: [{ message: 'older entry' }], hasMore: false },
  ];
  await page.route('**/api/logs?*', route => {
    const offset = Number(new URL(route.request().url()).searchParams.get('offset'));
    offsets.push(offset);
    const pageData = offset === 0 ? { offset, logs: [{ message: 'recent entry' }], hasMore: true } : olderPages.shift();
    return route.fulfill({ json: pageData });
  });
  await page.locator('[data-page="logs"]').click();
  await page.waitForFunction(() => document.getElementById('logsContainer').textContent.includes('recent entry'));
  for (const [i, error] of [/<b>read failed<\/b>/, /Invalid response/, /Invalid response/].entries()) {
    await page.evaluate(() => loadAllLogs());
    assert.match(await page.locator('#logsStatus').innerText(), error);
    assert.equal(await page.locator('#logsStatus b').count(), 0);
    assert.equal(offsets.length, i + 2);
    assert.equal(await page.locator('#logsLoadAllBtn').isDisabled(), false);
    assert.match(await page.locator('#logsContainer').innerText(), /recent entry/);
  }
  await page.evaluate(() => loadAllLogs());
  assert.deepEqual(offsets, [0, 1, 1, 1, 1]);
  assert.match(await page.locator('#logsContainer').innerText(), /older entry[\s\S]+recent entry/);
  assert.equal(await page.locator('#logsLoadAllBtn').isDisabled(), true);
}

async function checkSmsActions(page, dialogs) {
  let admission = 'deferred', status = 'retry_scheduled';
  await page.route('**/api/sms', route => route.fulfill({ json: { stats: {}, messages: [] } }));
  await page.route('**/api/sms/forward', route => route.fulfill({ status: 202, json: { id: 4, admission, delivered: false } }));
  await page.route('**/api/sms/forward/status?*', route => {
    assert.equal(new URL(route.request().url()).searchParams.get('id'), '4');
    const complete = status === 'manual_forward_success';
    return route.fulfill({ json: { id: 4, status, complete, delivered: complete } });
  });
  await page.route('**/api/sms/check', route => route.fulfill({ status: 409, json: { success: false, error: 'modem busy' } }));
  await page.locator('[data-page="sms"]').click();
  for (admission of ['queued', 'deferred']) {
    await page.evaluate(() => forwardSMS(4));
    assert.match(await page.locator('#smsForwardResult').innerText(), admission === 'queued' ? /#4 queued/ : /#4 scheduled for retry/);
  }
  await page.evaluate(() => checkForwardResult());
  assert.match(await page.locator('#smsForwardResult').innerText(), /#4: Retry scheduled/);
  status = 'manual_forward_success';
  await page.evaluate(() => checkForwardResult());
  assert.match(await page.locator('#smsForwardResult').innerText(), /#4: Manual forward ok/);
  const alert = page.waitForEvent('dialog');
  await page.locator('#sms [onclick="checkSMS()"]').click();
  await alert;
  assert.match(dialogs.at(-1), /modem busy/);
}

async function main() {
  const browser = await chromium.launch({ headless: true });
  const artifacts = fs.mkdtempSync(path.join(os.tmpdir(), 'sms-browser-test-'));
  try {
    for (const viewport of [{ width: 1440, height: 1000 }, { width: 390, height: 844 }]) {
      const context = await browser.newContext({ viewport, isMobile: viewport.width < 500, hasTouch: viewport.width < 500 });
      const page = await context.newPage();
      const errors = [];
      const dialogs = [];
      const saves = [];
      let resultPolls = 0;
      let rejectTest = false;
      let rejectSettings = false;
      page.on('pageerror', error => errors.push(error.message));
      page.on('dialog', async dialog => { dialogs.push(dialog.message()); await dialog.accept(); });
      await page.route('http://sms-forwarder.test/**', async route => {
        const request = route.request();
        const url = new URL(request.url());
        let status = 200;
        let body = { success: true };
        if (url.pathname === '/') {
          await route.fulfill({ contentType: 'text/html', body: html });
          return;
        }
        if (url.pathname === '/api/config') body = config;
        if (url.pathname === '/api/config/notification' && request.method() === 'POST') {
          const decoded = new Request(request.url(), { method: 'POST', headers: request.headers(), body: request.postDataBuffer() });
          saves.push(Object.fromEntries(await decoded.formData()));
          if (rejectSettings) {
            status = 400;
            body = { success: false, error: 'The watchdog timeout must be at least 65 seconds.' };
          }
        }
        if (url.pathname === '/api/test/notification') {
          if (rejectTest) {
            status = 503;
            body = { error: 'notification_test_busy' };
          } else if (request.method() === 'POST') {
            status = 202;
            resultPolls = 0;
            body = { id: 1, complete: false };
          } else {
            resultPolls++;
            body = { id: 1, complete: resultPolls >= 2, results: { bark: true, serverChan: true, telegram: false, dingtalk: true, feishu: false, custom: true }, total: 6, success: 4 };
          }
        }
        await route.fulfill({ status, contentType: 'application/json', body: JSON.stringify(body) });
      });
      await page.goto('http://sms-forwarder.test/#config');
      await page.waitForFunction(() => document.getElementById('bark-key-action')?.options[0]?.textContent === 'Keep unchanged');
      assert.equal(await page.locator('#bark-key').inputValue(), '');
      assert.equal(await page.locator('#bark-key').isDisabled(), true);
      assert.equal(await page.locator('#report-hour').inputValue(), '0');
      assert.equal(await page.locator('#sleep-mode').inputValue(), '0');
      assert.equal(await page.locator('#data-policy').inputValue(), '0');
      const tlsTimeout = page.locator('#tls-handshake-timeout');
      assert.equal(await tlsTimeout.inputValue(), '20');
      for (const invalid of ['0', '61', '1.5', '']) {
        await tlsTimeout.fill(invalid);
        assert.equal(await tlsTimeout.evaluate(input => input.checkValidity()), false);
        await page.locator('#notificationForm button[type="submit"]').click();
        assert.equal(saves.length, 0);
      }
      await tlsTimeout.fill('60');
      for (const channel of ['bark', 'serverchan', 'telegram', 'dingtalk', 'feishu', 'custom']) {
        await page.locator(`#${channel}-enabled`).uncheck();
      }
      await page.locator('#bark-key-action').selectOption('replace');
      await page.locator('#bark-key').fill('browser-test-token');
      await Promise.all([
        page.waitForResponse(response => response.url().endsWith('/api/config/notification')),
        page.waitForEvent('dialog'),
        page.locator('#notificationForm button[type="submit"]').click(),
      ]);
      assert.equal(saves[0].barkKey, 'browser-test-token');
      assert.equal(saves[0].tlsHandshakeTimeoutSeconds, '60');
      assert.equal(saves[0].barkKeyAction, 'replace');
      assert.equal(saves[0].serverChanKeyAction, 'keep');
      assert.equal(saves[0].serverChanKey, undefined);
      for (const channel of ['bark', 'serverchan', 'telegram', 'dingtalk', 'feishu', 'custom']) assert.equal(saves[0][`${channel}-enabled`], 'false');
      await page.locator('#bark-key-action').selectOption('clear');
      assert.equal(await page.locator('#bark-key').isDisabled(), true);
      assert.equal(await page.locator('#bark-key').inputValue(), '');
      await Promise.all([
        page.waitForResponse(response => response.url().endsWith('/api/config/notification')),
        page.waitForEvent('dialog'),
        page.locator('#notificationForm button[type="submit"]').click(),
      ]);
      assert.equal(saves[1].barkKeyAction, 'clear');
      assert.equal(saves[1].barkKey, undefined);
      rejectSettings = true;
      const [, saveFailureDialog] = await Promise.all([
        page.waitForResponse(response => response.url().endsWith('/api/config/notification')),
        page.waitForEvent('dialog'),
        page.locator('#notificationForm button[type="submit"]').click(),
      ]);
      assert.match(saveFailureDialog.message(), /at least 65 seconds/);
      assert.equal(await tlsTimeout.inputValue(), '60');
      rejectSettings = false;
      const testButton = page.locator('[onclick="testAllNotifications()"]');
      await testButton.click();
      await page.waitForFunction(() => !document.querySelector('[onclick="testAllNotifications()"]').disabled);
      assert.ok(resultPolls >= 2);
      const result = dialogs.at(-1);
      for (const channel of ['bark', 'serverChan', 'telegram', 'dingtalk', 'feishu', 'custom']) assert.ok(result.includes(channel));
      await page.evaluate(() => testNotification());
      assert.ok(resultPolls >= 2);
      assert.ok(dialogs.at(-1).includes('custom'));
      rejectTest = true;
      await testButton.click();
      await page.waitForFunction(() => !document.querySelector('[onclick="testAllNotifications()"]').disabled);
      assert.ok(dialogs.at(-1).includes('notification_test_busy'));
      assert.equal(await page.locator('[onclick="testNotification()"]').isDisabled(), false);
      delete config.tls.handshakeTimeoutSeconds;
      await page.evaluate(() => loadConfig());
      await page.waitForFunction(() => document.getElementById('tls-handshake-timeout').value === '5');
      config.tls.handshakeTimeoutSeconds = 20;
      const bounds = await page.evaluate(() => ({ width: innerWidth, scroll: document.documentElement.scrollWidth }));
      assert.equal(bounds.width, viewport.width);
      assert.ok(bounds.scroll <= bounds.width + 1, JSON.stringify(bounds));
      const overflows = await page.locator('#notificationForm input, #notificationForm select, #notificationForm button').evaluateAll(elements => elements.filter(element => {
        const rect = element.getBoundingClientRect();
        return rect.left < 0 || rect.right > innerWidth + 1 || element.scrollWidth > element.clientWidth + 2;
      }).map(element => element.id || element.textContent));
      assert.deepEqual(overflows, []);
      await page.locator('#notificationForm').screenshot({ path: path.join(artifacts, `notification-${viewport.width}.png`) });
      await checkCellularDashboard(page);
      await checkSdCardUi(page);
      await checkDebugAndLogs(page, dialogs);
      await checkSmsActions(page, dialogs);
      assert.deepEqual(errors, []);
      await context.close();
    }
    console.log(`Desktop/mobile browser regressions passed. Screenshots: ${artifacts}`);
  } finally {
    await browser.close();
  }
}
main().catch(error => { console.error(error); process.exitCode = 1; });

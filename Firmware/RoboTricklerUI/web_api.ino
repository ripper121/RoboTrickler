void handleHomePage()
{
  if (!loadWebFile("/"))
  {
    server.send(404, "text/plain", "Home page not found");
  }
}

void handleWifiSetupPortal()
{
  if (!loadWebFile("/system/ap/index.html"))
  {
    server.send(500, "text/plain", "WiFi setup page not found");
  }
}

void handleWifiScan()
{
  // Asynchronous scan: a blocking scanNetworks() freezes the display task for
  // several seconds because LVGL and server.handleClient() share that task.
  // Kick off the scan and answer 202 until results are ready; the AP setup
  // page polls until it receives the result array.
  int networkCount = WiFi.scanComplete();
  if (networkCount < 0)
  {
    if (networkCount != WIFI_SCAN_RUNNING)
    {
      WiFi.scanNetworks(true, true);
    }
    server.send(202, "application/json", "{\"scanning\":true}");
    return;
  }

  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "application/json", "");
  server.sendContent("[");
  for (int i = 0; i < networkCount; i++)
  {
    if (i > 0)
    {
      server.sendContent(",");
    }

    String item = "{\"ssid\":\"";
    item += jsonEscape(WiFi.SSID(i));
    item += "\",\"rssi\":";
    item += String(WiFi.RSSI(i));
    item += ",\"channel\":";
    item += String(WiFi.channel(i));
    item += ",\"secure\":";
    item += WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "false" : "true";
    item += "}";
    server.sendContent(item);
  }
  server.sendContent("]");
  WiFi.scanDelete();
}

void handleWifiSave()
{
  if (!webMutationAllowed() || !wifiSetupApActive)
  {
    server.send(403, "application/json", "{\"error\":\"setup mode required\"}");
    return;
  }
  if ((server.args() != 2) || !server.hasArg("ssid") || !server.hasArg("password") ||
      (server.clientContentLength() > 256))
  {
    server.send(400, "application/json", "{\"error\":\"invalid request\"}");
    return;
  }
  if (isTricklerRunning() || isCalibrationProfilePromptPending() ||
      isProfileTuneTestActive() || isWebFileUploadActive())
  {
    server.send(409, "application/json", "{\"error\":\"device busy\"}");
    return;
  }
  String ssid = server.arg("ssid");
  String password = server.arg("password");
  ssid.trim();
  if ((ssid.length() <= 0) || (ssid.length() >= sizeof(config.wifiSsid)) ||
      (password.length() >= sizeof(config.wifiPsk)))
  {
    server.send(400, "application/json", "{\"error\":\"invalid SSID or password length\"}");
    return;
  }

  strlcpy(config.wifiSsid, ssid.c_str(), sizeof(config.wifiSsid));
  strlcpy(config.wifiPsk, password.c_str(), sizeof(config.wifiPsk));
  if (!saveConfiguration("/config.txt", config))
  {
    server.send(500, "application/json", "{\"error\":\"configuration save failed\"}");
    return;
  }

  server.send(200, "application/json", "{\"saved\":true,\"rebooting\":true}");
  delay(500);
  ESP.restart();
}

// Firmware-served web pages take their text from the web language store
// (SD-Files/system/lang/<lang>.json, "web.firmware" object) so they match the
// localized static pages. The doc is parsed per request and freed on return, so
// it never sits resident in heap. Use loadWebLang() once per page, then webFwText().
bool loadWebLang(JsonDocument &doc)
{
  FilesystemLockGuard filesystemGuard;
  if (!filesystemGuard) return false;
  if (!activeFilesystemAvailable())
  {
    return false;
  }
  String language = normalizedLanguageCode();

  // Firmware-generated pages only consume web.firmware. Filtering while the
  // stream is parsed prevents all other web-page translations from ever being
  // copied into the JsonDocument's heap pool.
  JsonDocument filter;
  filter["web"]["firmware"] = true;

  String candidates[] = {
      "/system/lang/" + language + ".json",
      "/system/lang/en.json"};

  for (int i = 0; i < (int)(sizeof(candidates) / sizeof(candidates[0])); i++)
  {
    if (!ACTIVE_FS.exists(candidates[i].c_str()))
    {
      continue;
    }
    File file = ACTIVE_FS.open(candidates[i].c_str());
    if (!file)
    {
      continue;
    }
    DeserializationError error = deserializeJson(
        doc, file, DeserializationOption::Filter(filter));
    file.close();
    if (!error && doc["web"]["firmware"].is<JsonObject>())
    {
      return true;
    }
    doc.clear();
  }
  return false;
}

const char *webFwText(JsonDocument &doc, const char *key, const char *fallback)
{
  JsonVariant value = doc["web"]["firmware"][key];
  if (!value.isNull())
  {
    const char *text = value.as<const char *>();
    if ((text != nullptr) && (text[0] != '\0'))
    {
      return text;
    }
  }
  return fallback;
}

String webPageHead(const char *title)
{
  return String("<!DOCTYPE html><html><head><meta charset='UTF-8'>"
                "<meta name='viewport' content='width=device-width, initial-scale=1'>"
                "<link rel='icon' type='image/x-icon' href='/system/resources/favicon.ico'>"
                "<title>") +
         title +
         "</title><link rel='stylesheet' href='/system/resources/style.css'></head>"
         "<body><div class='card'>";
}

String webPageFoot()
{
  return String("</div></body></html>");
}

String webBackButtonHtml(JsonDocument &doc)
{
  return String("<button class='button' onClick='javascript:history.back()'>") + webFwText(doc, "back", "Back") + "</button>";
}

String webStatusPage(const char *messageKey, const char *messageFallback)
{
  JsonDocument doc;
  loadWebLang(doc);
  return webPageHead(webFwText(doc, "statusTitle", "Robo-Trickler")) +
         "<h3>" + webFwText(doc, messageKey, messageFallback) + "</h3><br>" +
         webBackButtonHtml(doc) + webPageFoot();
}

void handleReboot()
{
  if (!webMutationAllowed()) return;
  if (isTricklerRunning() || isWebFileUploadActive())
  {
    server.send(409, "text/plain", "Device busy");
    return;
  }
  server.send(200, "text/html", webStatusPage("rebootNow", "Reboot now."));
  ESP.restart();
}

void handleGetTarget()
{
  server.send(200, "text/plain", weightToString(config.targetWeight));
}

void handleGetTricklerState()
{
  // Polled frequently by the web UI, so build the small fixed-shape response in a
  // stack buffer instead of churning a JsonDocument + String on every request.
  char response[96];
  char weightText[16];
  char unit[WEIGHT_UNIT_LEN];
  uint8_t trickle = 0;
  TricklerState state;
  float currentWeight;
  getTricklerRuntimeSnapshot(state, currentWeight);
  if (state == TRICKLER_RUNNING)
  {
    trickle = 1;
  }
  else if (state == TRICKLER_FINISHED)
  {
    trickle = 2;
  }
  if (isfinite(currentWeight))
  {
    formatWeight(weightText, sizeof(weightText), currentWeight);
  }
  else
  {
    strlcpy(weightText, "null", sizeof(weightText));
  }
  // The unit as the scale last sent it: "g", "gn", or "" if its lines name none.
  // Only these fixed strings are ever stored, so no JSON escaping is needed.
  getScaleUnitSnapshot(unit, sizeof(unit));
  snprintf(response, sizeof(response), "{\"weight\":%s,\"running\":%s,\"trickle\":%u,\"unit\":\"%s\"}",
           weightText,
           ((state == TRICKLER_RUNNING) || (state == TRICKLER_FINISHED)) ? "true" : "false",
           (unsigned int)trickle,
           unit);
  server.send(200, "application/json", response);
}

void handleSetTarget()
{
  if (!webMutationAllowed()) return;
  if ((server.args() != 1) || !server.hasArg("targetWeight") ||
      (server.clientContentLength() > 64))
  {
    server.send(400, "text/plain", "Invalid target");
    return;
  }
  // Rewriting the target weight (and its profile file) mid-run races the Core 1
  // state machine that is actively reading config.targetWeight, so refuse while
  // trickling, matching handleSetProfile()/handleStart().
  if (isTricklerRunning() || isWebFileUploadActive())
  {
    server.send(409, "text/html", webStatusPage("running", "Running..."));
    return;
  }

  // Browser clients keep the documented immediate-save behavior. Mark the
  // in-memory edit dirty first so a failed web save is retried on the next Start.
  for (uint8_t i = 0; i < server.args(); i++)
  {
    if (server.argName(i) == "targetWeight")
    {
      String input = server.arg(i);
      char *end = NULL;
      float requestedWeight = strtof(input.c_str(), &end);
      if ((end == input.c_str()) || (*end != '\0') || !isfinite(requestedWeight))
      {
        server.send(400, "text/plain", "Invalid target");
        return;
      }
      if ((requestedWeight <= WEIGHT_MIN) || (requestedWeight > WEIGHT_MAX))
      {
        server.send(400, "text/plain", "Invalid target");
        return;
      }
      if ((requestedWeight > WEIGHT_MIN) && (requestedWeight <= WEIGHT_MAX))
      {
        if (config.targetWeight != requestedWeight)
        {
          targetWeightUnsaved = true;
          saveTargetWeight(requestedWeight);
        }
      }
    }
  }
  server.send(200, "text/html", webStatusPage("valueSet", "Value set."));
}

void handleSetProfile()
{
  if (!webMutationAllowed()) return;
  if ((server.args() != 1) || !server.hasArg("profileNumber") ||
      (server.clientContentLength() > 64))
  {
    server.send(400, "text/plain", "Invalid profile");
    return;
  }
  if (isTricklerRunning() || isWebFileUploadActive())
  {
    server.send(409, "text/html", webStatusPage("running", "Running..."));
    return;
  }

  for (uint8_t i = 0; i < server.args(); i++)
  {
    if (server.argName(i) == "profileNumber")
    {
      String input = server.arg(i);
      char *end = NULL;
      long profileNumber = strtol(input.c_str(), &end, 10);
      if ((end == input.c_str()) || (*end != '\0') || (profileNumber < 0) ||
          (profileNumber >= profileListCount))
      {
        server.send(400, "text/plain", "Invalid profile");
        return;
      }
      setProfile((int)profileNumber);
    }
  }
  server.send(200, "text/html", webStatusPage("valueSet", "Value set."));
}

void handleGetProfile()
{
  server.send(200, "text/plain", String(config.profileName));
}

void handleGetLanguage()
{
  server.send(200, "text/plain", String(config.language));
}

void handleGetProfileList()
{
  // Stream the entries instead of concatenating one growing String in heap.
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "application/json", "");
  server.sendContent("[");
  for (int i = 0; i < profileListCount; i++)
  {
    server.sendContent((i > 0) ? ",\"" : "\"");
    server.sendContent(jsonEscape(String(profileList[i])));
    server.sendContent("\"");
  }
  server.sendContent("]");
}

void handleStart()
{
  if (!webMutationAllowed()) return;
  if (isWebFileUploadActive())
  {
    server.send(409, "text/html", webStatusPage("invalidProfile", "Filesystem busy"));
    return;
  }
  startTrickler();
  bool running = isTricklerRunning();
  server.send(running ? 200 : 409, "text/html",
              webStatusPage(running ? "running" : "invalidProfile",
                            running ? "Running..." : "Invalid profile!"));
}
void handleStop()
{
  if (!webMutationAllowed()) return;
  stopTrickler();
  server.send(200, "text/html", webStatusPage("stopped", "Stopped..."));
}


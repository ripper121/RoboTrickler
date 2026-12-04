static byte profileStepperNumber(int stepperId)
{
  if (stepperId == 1)
  {
    return 1;
  }
  if (stepperId == 2)
  {
    return 2;
  }
  return 0;
}

// JSON object keys are always strings, so the stepper map is keyed by "1"/"2".
static const char *profileStepperName(byte stepperNumber)
{
  return stepperNumber == 2 ? "2" : "1";
}

static bool hasOnlyFields(JsonObject object, const char *const *allowedFields, size_t allowedCount)
{
  for (JsonPair field : object)
  {
    const char *fieldName = field.key().c_str();
    bool allowed = false;
    for (size_t i = 0; i < allowedCount; i++)
    {
      if (strcmp(fieldName, allowedFields[i]) == 0)
      {
        allowed = true;
        break;
      }
    }
    if (!allowed)
    {
      return false;
    }
  }
  return true;
}

static bool hasRequiredProfileFields(JsonObject profileEntry)
{
  static const char *const stepperFields[] = {"id", "steps", "rpm", "reverse"};
  JsonObject stepper = profileEntry["stepper"].as<JsonObject>();
  return !profileEntry.isNull() && (profileEntry.size() == 3) &&
         !profileEntry["diffWeight"].isNull() &&
         !profileEntry["measurements"].isNull() &&
         !stepper.isNull() && (stepper.size() > 0) && (stepper.size() <= 4) &&
         !stepper["steps"].isNull() &&
         hasOnlyFields(stepper, stepperFields, sizeof(stepperFields) / sizeof(stepperFields[0]));
}

static bool hasCalibrationProfileFields(JsonObject profileEntry)
{
  // The calibration profile is the one special case that expresses its throw in
  // motor revolutions (hardware-independent) instead of raw steps; steps are
  // derived from config.motorStepsPerRev when the entry is loaded.
  JsonObject stepper = profileEntry["stepper"].as<JsonObject>();
  return !profileEntry.isNull() && (profileEntry.size() == 2) &&
         !profileEntry["measurements"].isNull() &&
         !stepper.isNull() && (stepper.size() == 4) &&
         !stepper["id"].isNull() &&
         !stepper["revolutions"].isNull() &&
         !stepper["rpm"].isNull() &&
         !stepper["reverse"].isNull();
}

static bool hasRequiredNormalProfileFields(JsonObject profile)
{
  static const char *const generalFields[] = {
      "targetWeight", "tolerance", "alarmThreshold", "weightGap",
      "trickleMapLimitFactor", "bulkStepper", "startAtZero",
      "sessionCounter", "measurements"};
  static const char *const stepperMapFields[] = {"1", "2"};
  static const char *const stepperFields[] = {"enabled", "weightPerRev", "rpm"};
  JsonObject general = profile["general"].as<JsonObject>();
  JsonObject stepperMap = profile["stepper"].as<JsonObject>();
  JsonObject stepper1 = stepperMap["1"].as<JsonObject>();
  JsonObject stepper2 = stepperMap["2"].as<JsonObject>();
  JsonArray trickleMap = profile["trickleMap"].as<JsonArray>();
  return !profile.isNull() && (profile.size() == 3) &&
         !general.isNull() && (general.size() > 0) && (general.size() <= 9) &&
         !general["targetWeight"].isNull() &&
         hasOnlyFields(general, generalFields, sizeof(generalFields) / sizeof(generalFields[0])) &&
         !stepperMap.isNull() && (stepperMap.size() > 0) && (stepperMap.size() <= 2) &&
         hasOnlyFields(stepperMap, stepperMapFields, sizeof(stepperMapFields) / sizeof(stepperMapFields[0])) &&
         !stepper1.isNull() && (stepper1.size() > 0) && (stepper1.size() <= 3) &&
         !stepper1["weightPerRev"].isNull() &&
         hasOnlyFields(stepper1, stepperFields, sizeof(stepperFields) / sizeof(stepperFields[0])) &&
         (stepper2.isNull() || ((stepper2.size() <= 3) &&
          hasOnlyFields(stepper2, stepperFields, sizeof(stepperFields) / sizeof(stepperFields[0])))) &&
         !trickleMap.isNull() && (trickleMap.size() > 0) &&
         (trickleMap.size() <= PROFILE_MAX_ENTRIES);
}

static bool hasRequiredConfigurationFields(JsonObject doc)
{
  static const char *const configFields[] = {
      "wifi", "scale", "stepper", "activeProfile", "beeper", "language",
      "display", "totalCounter", "firmwareUpdate"};
  JsonObject wifi = doc["wifi"].as<JsonObject>();
  JsonObject scale = doc["scale"].as<JsonObject>();
  JsonObject stepper = doc["stepper"].as<JsonObject>();
  JsonObject display = doc["display"].as<JsonObject>();
  JsonObject totalCounter = doc["totalCounter"].as<JsonObject>();
  JsonObject firmwareUpdate = doc["firmwareUpdate"].as<JsonObject>();
  return !doc.isNull() && (doc.size() >= 8) && (doc.size() <= 9) &&
         hasOnlyFields(doc, configFields, sizeof(configFields) / sizeof(configFields[0])) &&
         !wifi.isNull() && (wifi.size() == 7) &&
         !wifi["enabled"].isNull() &&
         !wifi["ssid"].isNull() &&
         !wifi["psk"].isNull() &&
         !wifi["ipStatic"].isNull() &&
         !wifi["ipGateway"].isNull() &&
         !wifi["ipSubnet"].isNull() &&
         !wifi["ipDns"].isNull() &&
         !scale.isNull() && (scale.size() == 3) &&
         !scale["protocol"].isNull() &&
         !scale["customCode"].isNull() &&
         !scale["baud"].isNull() &&
         !stepper.isNull() && (stepper.size() == 1) &&
         !stepper["stepsPerRev"].isNull() &&
         !doc["activeProfile"].isNull() &&
         !doc["beeper"].isNull() &&
         !doc["language"].isNull() &&
         (display.isNull() || ((display.size() == 1) && !display["rotate180"].isNull())) &&
         !totalCounter.isNull() && (totalCounter.size() == 2) &&
         !totalCounter["enable"].isNull() &&
         !totalCounter["count"].isNull() &&
         !firmwareUpdate.isNull() && (firmwareUpdate.size() == 1) &&
         !firmwareUpdate["check"].isNull();
}

static bool isCalibrationProfileFile(const char *filename)
{
  String normalized = String(filename);
  normalized.replace("\\", "/");
  normalized.toLowerCase();
  return (normalized == CALIBRATE_PROFILE_NAME ".txt") ||
         normalized.endsWith("/" CALIBRATE_PROFILE_NAME ".txt");
}

static String sdFilenameError(const char *key, const char *filename)
{
  return String(langText(key)) + filename;
}

static String sdProfileEntryError(const char *key, const char *filename, int itemNumber)
{
  return String(langText(key)) + filename + langText("err_entry") + String(itemNumber);
}

static bool loadProfileEntry(JsonObject profileEntry, int itemNumber, const char *filename,
                             Config *destination, int motorStepsPerRev, int &entryCount,
                             bool showErrors, bool calibrationEntry)
{
  bool hasRequiredFields = calibrationEntry ? hasCalibrationProfileFields(profileEntry)
                                            : hasRequiredProfileFields(profileEntry);
  if (!hasRequiredFields)
  {
    if (showErrors)
    {
      const char *errorKey = calibrationEntry ? "err_required_calibration_profile" : "err_required_profile_entry";
      setSdReadError(sdProfileEntryError("err_incomplete_profile_entry", filename, itemNumber) + langText(errorKey));
      DEBUG_PRINT("Incomplete profile entry: ");
      DEBUG_PRINTLN(itemNumber);
    }
    return false;
  }

  JsonObject stepper = profileEntry["stepper"].as<JsonObject>();
  byte stepperNumber = profileStepperNumber(stepper["id"] | 1);
  int stepperRpm = stepper["rpm"] | 200;
  int measurements = profileEntry["measurements"] | 5;
  float profileWeight = calibrationEntry ? 0.0 : (profileEntry["diffWeight"] | 0.0);
  // The calibration profile is special: it stores its throw as motor
  // revolutions, which we convert to steps using the configured steps-per-rev.
  // Normal map entries continue to carry raw steps.
  long profileSteps;
  if (calibrationEntry)
  {
    float profileRevolutions = stepper["revolutions"] | 0.0;
    double calculatedSteps = (double)profileRevolutions * (double)motorStepsPerRev;
    profileSteps = (isfinite(calculatedSteps) && (calculatedSteps > 0.0) &&
                    (calculatedSteps <= (double)LONG_MAX))
                       ? lround(calculatedSteps) : 0;
  }
  else
  {
    profileSteps = stepper["steps"] | 0;
  }
  if ((stepperNumber < 1) || (stepperNumber > 2) || (stepperRpm <= 0) ||
      ((uint64_t)motorStepsPerRev * (uint64_t)stepperRpm > MAX_MOTOR_STEPS_RPM_PRODUCT) ||
      (measurements < 0) || !isfinite(profileWeight) || (profileWeight < 0) || (profileSteps <= 0))
  {
    if (showErrors)
    {
      setSdReadError(sdProfileEntryError("err_invalid_profile_values", filename, itemNumber));
      DEBUG_PRINT("Invalid profile values in entry: ");
      DEBUG_PRINTLN(itemNumber);
    }
    return false;
  }

  if (entryCount >= PROFILE_MAX_ENTRIES)
  {
    return true;
  }

  int entryIndex = entryCount;
  if (destination != NULL)
  {
    destination->profileStepper[entryIndex] = stepperNumber;
    destination->profileDiffWeight[entryIndex] = profileWeight;
    destination->profileSteps[entryIndex] = profileSteps;
    destination->profileRpm[entryIndex] = stepperRpm;
    destination->profileMeasurements[entryIndex] = measurements;
    if (stepper["reverse"] | false)
    {
      destination->profileReverseMask |= (uint16_t)(1U << entryIndex);
    }
  }
  entryCount++;
  if (destination != NULL)
  {
    destination->profileEntryCount = entryCount;
  }
  return true;
}

static bool loadProfileEntries(JsonObject doc, const char *filename, Config *destination,
                               int motorStepsPerRev, bool showErrors)
{
  int entryCount = destination != NULL ? destination->profileEntryCount : 0;
  if (isCalibrationProfileFile(filename))
  {
    if (!hasCalibrationProfileFields(doc))
    {
      if (showErrors)
      {
        setSdReadError(sdFilenameError("err_calibration_profile_incomplete", filename) + langText("err_required_calibration_profile"));
        DEBUG_PRINTLN("Calibration profile does not match the current schema");
      }
      return false;
    }
    return loadProfileEntry(doc, 1, filename, destination, motorStepsPerRev,
                            entryCount, showErrors, true);
  }

  if (!hasRequiredNormalProfileFields(doc))
  {
    if (showErrors)
    {
      setSdReadError(sdFilenameError("err_profile_schema_invalid", filename));
      DEBUG_PRINTLN("Profile does not match the current schema");
    }
    return false;
  }

  JsonArray trickleMap = doc["trickleMap"].as<JsonArray>();
  int itemNumber = 1;
  for (JsonVariant item : trickleMap)
  {
    if (!loadProfileEntry(item.as<JsonObject>(), itemNumber, filename, destination,
                          motorStepsPerRev, entryCount, showErrors, false))
    {
      return false;
    }
    itemNumber++;
  }
  return entryCount > 0;
}

String profileFilename(const char *profileName)
{
  return "/profiles/" + String(profileName) + ".txt";
}

// Recover and commit replace-in-place writes without first destroying the last
// known-good file. A .bak file is retained only across the short rename window;
// if power is lost there, the next read restores it automatically.
bool recoverInterruptedFileReplacement(const String &filename)
{
  String backupFilename = filename + ".bak";
  if (ACTIVE_FS.exists(filename.c_str()))
  {
    if (ACTIVE_FS.exists(backupFilename.c_str()))
    {
      ACTIVE_FS.remove(backupFilename.c_str());
    }
    return true;
  }

  if (!ACTIVE_FS.exists(backupFilename.c_str()))
  {
    return true;
  }
  return ACTIVE_FS.rename(backupFilename.c_str(), filename.c_str());
}

bool replaceFileWithTemp(const String &filename, const String &tempFilename)
{
  if (!recoverInterruptedFileReplacement(filename))
  {
    return false;
  }
  String backupFilename = filename + ".bak";
  ACTIVE_FS.remove(backupFilename.c_str());

  bool hadOriginal = ACTIVE_FS.exists(filename.c_str());
  if (hadOriginal && !ACTIVE_FS.rename(filename.c_str(), backupFilename.c_str()))
  {
    return false;
  }

  if (!ACTIVE_FS.rename(tempFilename.c_str(), filename.c_str()))
  {
    if (hadOriginal)
    {
      ACTIVE_FS.rename(backupFilename.c_str(), filename.c_str());
    }
    return false;
  }

  if (hadOriginal)
  {
    ACTIVE_FS.remove(backupFilename.c_str());
  }
  return true;
}

String sdReadError = "";

void setSdReadError(const String &message)
{
  sdReadError = message;
}

String getSdReadError()
{
  return sdReadError;
}

void setDefaultConfiguration(Config &config)
{
  config.wifiEnabled = true;
  strlcpy(config.wifiSsid, "", sizeof(config.wifiSsid));
  strlcpy(config.wifiPsk, "", sizeof(config.wifiPsk));
  strlcpy(config.wifiIpStatic, "", sizeof(config.wifiIpStatic));
  strlcpy(config.wifiIpGateway, "", sizeof(config.wifiIpGateway));
  strlcpy(config.wifiIpSubnet, "", sizeof(config.wifiIpSubnet));
  strlcpy(config.wifiIpDns, "", sizeof(config.wifiIpDns));
  strlcpy(config.scaleProtocol, "GG", sizeof(config.scaleProtocol));
  strlcpy(config.scaleCustomCode, "", sizeof(config.scaleCustomCode));
  config.scaleBaud = 9600;
  config.motorStepsPerRev = DEFAULT_MOTOR_STEPS_PER_REV;
  strlcpy(config.profileName, CALIBRATE_PROFILE_NAME, sizeof(config.profileName));
  config.targetWeight = 40.0;
  strlcpy(config.beeper, "done", sizeof(config.beeper));
  strlcpy(config.language, "en", sizeof(config.language));
  config.displayRotate180 = false;
  config.fwUpdateCheck = true;
  config.totalCounterEnable = false;
  config.totalCount = 0;
  config.profileTrickleMapLimitFactor = DEFAULT_TRICKLE_MAP_LIMIT_FACTOR;
  config.profileStartAtZero = false;
  config.profileSessionCounter = false;
}

// Recreate /profiles/calibrate.txt from the built-in template. The calibration
// profile is a fixed firmware concept that must always be available, so if the
// file is lost or corrupt we regenerate it instead of boot-looping. The fields
// mirror the shipped SD-Files/profiles/calibrate.txt. Returns true once the
// default file is written to disk.
bool writeDefaultCalibrateProfile()
{
  FilesystemLockGuard filesystemGuard;
  if (!filesystemGuard || isWebFileUploadActive() || !activeFilesystemAvailable())
  {
    return false;
  }
  if (!ACTIVE_FS.exists("/profiles") && !ACTIVE_FS.mkdir("/profiles"))
  {
    updateDisplayLog(langText("msg_profiles_folder_failed"), true);
    return false;
  }

  JsonDocument doc;
  doc["measurements"] = 10;
  JsonObject stepper = doc["stepper"].to<JsonObject>();
  stepper["id"] = 1;
  stepper["revolutions"] = 100;
  stepper["rpm"] = 200;
  stepper["reverse"] = false;

  const char *filename = "/profiles/calibrate.txt";
  String tempFilename = String(filename) + ".tmp";
  ACTIVE_FS.remove(tempFilename.c_str());
  File file = ACTIVE_FS.open(tempFilename.c_str(), FILE_WRITE);
  if (!file)
  {
    updateDisplayLog(langText("msg_profile_file_create_failed"), true);
    return false;
  }

  bool written = serializeJsonPretty(doc, file) > 0;
  file.flush();
  file.close();
  if (!written)
  {
    ACTIVE_FS.remove(tempFilename.c_str());
    updateDisplayLog(langText("msg_profile_file_write_failed"), true);
    return false;
  }

  if (!replaceFileWithTemp(filename, tempFilename))
  {
    ACTIVE_FS.remove(tempFilename.c_str());
    updateDisplayLog(langText("msg_profile_file_write_failed"), true);
    return false;
  }

  DEBUG_PRINTLN("Wrote default calibration profile");
  return true;
}

// Load the calibration profile into config, regenerating its file from the
// built-in template first if the existing one is missing or corrupt. Returns
// true only when config ends up holding a valid calibration profile.
bool ensureCalibrateProfile(Config &config)
{
  if (loadProfile(profileFilename(CALIBRATE_PROFILE_NAME).c_str(), config))
  {
    return true;
  }

  DEBUG_PRINTLN("Calibration profile unusable; rewriting default");
  if (!writeDefaultCalibrateProfile())
  {
    return false;
  }
  refreshProfileList();
  return loadProfile(profileFilename(CALIBRATE_PROFILE_NAME).c_str(), config);
}

bool loadProfile(const char *filename, Config &config)
{
  FilesystemLockGuard filesystemGuard;
  if (!filesystemGuard || isWebFileUploadActive() || !activeFilesystemAvailable())
  {
    setSdReadError(sdFilenameError("err_could_not_open_profile_file", filename));
    return false;
  }
  setSdReadError("");
  String infoText = String(langText("status_loading_profile")) + filename;
  updateDisplayLog(infoText, true);

  if (!recoverInterruptedFileReplacement(filename) || !ACTIVE_FS.exists(filename))
  {
    setSdReadError(sdFilenameError("err_profile_file_not_found", filename));
    DEBUG_PRINTLN("Profile not found:");
    DEBUG_PRINTLN(filename);
    return false;
  }

  // Dump config file
#if DEBUG
  printFile(filename);
#endif

  // Open file for reading
  File file = ACTIVE_FS.open(filename);
  if (!file)
  {
    setSdReadError(sdFilenameError("err_could_not_open_profile_file", filename));
    DEBUG_PRINT("Failed to open profile: ");
    DEBUG_PRINTLN(filename);
    return false;
  }

  JsonDocument doc;

  // Deserialize the JSON document
  DeserializationError error = deserializeJson(doc, file);

  if (error || !doc.is<JsonObject>())
  {
    String errorText = error ? String(error.c_str()) : String(langText("err_root_not_json"));
    setSdReadError(sdFilenameError("err_profile_json_parse_failed", filename) + "\n" + errorText);
    DEBUG_PRINT("deserializeJson() failed on : ");
    DEBUG_PRINT(filename);
    DEBUG_PRINT(" /");
    DEBUG_PRINTLN(errorText);
    file.close();
    return false;
  }

  // Reset profile-only fields before applying the selected JSON file so values
  // from the previous profile cannot leak into a partially specified profile.
  config.targetWeight = 40.0;
  config.profileTolerance = 0.000;
  config.profileAlarmThreshold = 0.000;
  config.profileWeightGap = 1.000;
  config.profileTrickleMapLimitFactor = DEFAULT_TRICKLE_MAP_LIMIT_FACTOR;
  config.profileBulkStepper = 1;
  config.profileGeneralMeasurements = 20;
  config.profileStartAtZero = false;
  config.profileSessionCounter = false;
  config.profileEntryCount = 0;
  for (int i = 0; i < 3; i++)
  {
    config.profileStepperEnabled[i] = false;
    config.profileStepperWeightPerRev[i] = 0.0;
    config.profileStepperRpm[i] = 0;
  }
  config.profileStepperEnabled[1] = true;
  config.profileStepperRpm[1] = 200;
  config.profileStepperWeightPerRev[2] = 10.0;
  config.profileStepperRpm[2] = 200;
  for (int i = 0; i < PROFILE_MAX_ENTRIES; i++)
  {
    config.profileStepper[i] = 1;
    config.profileDiffWeight[i] = 0;
    config.profileSteps[i] = 0;
    config.profileRpm[i] = 0;
    config.profileMeasurements[i] = 0;
  }
  config.profileReverseMask = 0;

  JsonObject general = doc["general"].as<JsonObject>();
  bool hasGeneralMeasurements = false;
  if (!general.isNull())
  {
    config.targetWeight = general["targetWeight"] | config.targetWeight;
    config.profileTolerance = general["tolerance"] | 0.000;
    config.profileAlarmThreshold = general["alarmThreshold"] | 0.000;
    config.profileWeightGap = general["weightGap"] | 1.000;
    config.profileTrickleMapLimitFactor = general["trickleMapLimitFactor"] | DEFAULT_TRICKLE_MAP_LIMIT_FACTOR;
    config.profileBulkStepper = profileStepperNumber(general["bulkStepper"] | 1);
    config.profileStartAtZero = general["startAtZero"] | false;
    config.profileSessionCounter = general["sessionCounter"] | false;
    if (config.profileBulkStepper == 0)
    {
      config.profileBulkStepper = 1;
    }
    hasGeneralMeasurements = !general["measurements"].isNull();
    config.profileGeneralMeasurements = general["measurements"] | 20;
    if (config.profileGeneralMeasurements < 0)
    {
      config.profileGeneralMeasurements = 20;
    }
    if (!isfinite(config.profileTrickleMapLimitFactor) ||
        config.profileTrickleMapLimitFactor < MIN_TRICKLE_MAP_LIMIT_FACTOR ||
        config.profileTrickleMapLimitFactor > MAX_TRICKLE_MAP_LIMIT_FACTOR)
    {
      config.profileTrickleMapLimitFactor = DEFAULT_TRICKLE_MAP_LIMIT_FACTOR;
    }
  }
  // Keep a profile file with an out-of-range targetWeight inside the weight domain.
  config.targetWeight = clampWeight(config.targetWeight);

  JsonObject stepperMap = doc["stepper"].as<JsonObject>();
  if (!stepperMap.isNull())
  {
    for (int stepperNumber = 1; stepperNumber <= 2; stepperNumber++)
    {
      JsonObject stepper = stepperMap[profileStepperName(stepperNumber)].as<JsonObject>();
      if (!stepper.isNull())
      {
        config.profileStepperEnabled[stepperNumber] = stepper["enabled"] | config.profileStepperEnabled[stepperNumber];
        config.profileStepperWeightPerRev[stepperNumber] = stepper["weightPerRev"] | config.profileStepperWeightPerRev[stepperNumber];
        int rpm = stepper["rpm"] | config.profileStepperRpm[stepperNumber];
        if ((rpm <= 0) ||
            ((uint64_t)config.motorStepsPerRev * (uint64_t)rpm > MAX_MOTOR_STEPS_RPM_PRODUCT))
        {
          setSdReadError(sdFilenameError("err_invalid_profile_values", filename));
          file.close();
          return false;
        }
        config.profileStepperRpm[stepperNumber] = rpm;
      }
    }
  }

  if (!loadProfileEntries(doc.as<JsonObject>(), filename, &config, config.motorStepsPerRev, true))
  {
    if (getSdReadError().length() <= 0)
    {
      setSdReadError(sdFilenameError("err_profile_has_no_entries", filename));
      DEBUG_PRINTLN("Profile has no entries");
    }
    file.close();
    return false;
  }
  if (!hasGeneralMeasurements && isCalibrationProfileFile(filename) && (config.profileEntryCount > 0))
  {
    config.profileGeneralMeasurements = config.profileMeasurements[0];
  }
  
  file.close();

  infoText = String(langText("status_profile_ready")) + config.profileName;
  updateDisplayLog(infoText, true);
  return true;
}

// Loads the configuration from a file
bool loadConfiguration(const char *filename, Config &config)
{
  FilesystemLockGuard filesystemGuard;
  if (!filesystemGuard || isWebFileUploadActive() || !activeFilesystemAvailable())
  {
    setDefaultConfiguration(config);
    setSdReadError(sdFilenameError("err_could_not_open_config_file", filename));
    return false;
  }
  setSdReadError("");
  setDefaultConfiguration(config);
  if (!recoverInterruptedFileReplacement(filename))
  {
    setSdReadError(sdFilenameError("err_could_not_open_config_file", filename));
    return false;
  }

  // Dump config file
#if DEBUG
  printFile(filename);
#endif

  // Open file for reading
  File file = ACTIVE_FS.open(filename);
  if (!file)
  {
    setSdReadError(sdFilenameError("err_could_not_open_config_file", filename));
    DEBUG_PRINT("Failed to open config: ");
    DEBUG_PRINTLN(filename);
    return 0;
  }

  JsonDocument doc;

  // Deserialize the JSON document
  DeserializationError error = deserializeJson(doc, file);

  if (error || !doc.is<JsonObject>())
  {
    String errorText = error ? String(error.c_str()) : String(langText("err_root_not_json"));
    setSdReadError(sdFilenameError("err_config_json_parse_failed", filename) + "\n" + errorText);
    DEBUG_PRINT("deserializeJson() failed on config.txt: ");
    DEBUG_PRINTLN(errorText);
    file.close();
    return 0;
  }

  if (!hasRequiredConfigurationFields(doc.as<JsonObject>()))
  {
    setSdReadError(sdFilenameError("err_config_schema_invalid", filename));
    DEBUG_PRINTLN("Configuration does not match the current schema");
    file.close();
    return 0;
  }

  config.wifiEnabled = doc["wifi"]["enabled"] | config.wifiEnabled;
  strlcpy(config.wifiSsid, doc["wifi"]["ssid"] | config.wifiSsid, sizeof(config.wifiSsid));
  strlcpy(config.wifiPsk, doc["wifi"]["psk"] | config.wifiPsk, sizeof(config.wifiPsk));
  strlcpy(config.wifiIpStatic, doc["wifi"]["ipStatic"] | config.wifiIpStatic, sizeof(config.wifiIpStatic));
  strlcpy(config.wifiIpGateway, doc["wifi"]["ipGateway"] | config.wifiIpGateway, sizeof(config.wifiIpGateway));
  strlcpy(config.wifiIpSubnet, doc["wifi"]["ipSubnet"] | config.wifiIpSubnet, sizeof(config.wifiIpSubnet));
  strlcpy(config.wifiIpDns, doc["wifi"]["ipDns"] | config.wifiIpDns, sizeof(config.wifiIpDns));
  strlcpy(config.scaleProtocol, doc["scale"]["protocol"] | config.scaleProtocol, sizeof(config.scaleProtocol));
  strlcpy(config.scaleCustomCode, doc["scale"]["customCode"] | config.scaleCustomCode, sizeof(config.scaleCustomCode));
  config.scaleBaud = doc["scale"]["baud"] | config.scaleBaud;
  config.motorStepsPerRev = doc["stepper"]["stepsPerRev"] | config.motorStepsPerRev;
  if ((config.motorStepsPerRev <= 0) || (config.motorStepsPerRev > MAX_MOTOR_STEPS_PER_REV))
  {
    config.motorStepsPerRev = DEFAULT_MOTOR_STEPS_PER_REV;
  }
  strlcpy(config.profileName, doc["activeProfile"] | config.profileName, sizeof(config.profileName));
  strlcpy(config.beeper, doc["beeper"] | config.beeper, sizeof(config.beeper));
  strlcpy(config.language, doc["language"] | config.language, sizeof(config.language));
  config.displayRotate180 = doc["display"]["rotate180"] | config.displayRotate180;
  config.totalCounterEnable = doc["totalCounter"]["enable"] | config.totalCounterEnable;
  config.totalCount = doc["totalCounter"]["count"] | config.totalCount;
  if (config.totalCount < 0)
  {
    config.totalCount = 0;
  }

  // firmwareUpdate.url is intentionally firmware-only; only the check flag is configurable.
  config.fwUpdateCheck = doc["firmwareUpdate"]["check"] | config.fwUpdateCheck;

  file.close();

  persistedTotalCount = config.totalCount;
  return 1;
}

// Open a profile file and parse it into doc. Sets the SD read error and returns
// false on open/parse failure. Shared by the read-modify-write profile helpers.
static bool loadProfileDocument(const String &filename, JsonDocument &doc)
{
  if (!activeFilesystemAvailable())
  {
    setSdReadError(sdFilenameError("err_could_not_open_profile_file", filename.c_str()));
    return false;
  }
  if (!recoverInterruptedFileReplacement(filename))
  {
    setSdReadError(sdFilenameError("err_could_not_open_profile_file", filename.c_str()));
    return false;
  }
  File file = ACTIVE_FS.open(filename.c_str());
  if (!file)
  {
    setSdReadError(sdFilenameError("err_could_not_open_profile_file", filename.c_str()));
    DEBUG_PRINT("Failed to open profile: ");
    DEBUG_PRINTLN(filename);
    return false;
  }

  DeserializationError error = deserializeJson(doc, file);
  file.close();
  if (error || !doc.is<JsonObject>())
  {
    String errorText = error ? String(error.c_str()) : String(langText("err_root_not_json"));
    setSdReadError(sdFilenameError("err_profile_json_parse_failed", filename.c_str()) + "\n" + errorText);
    DEBUG_PRINT("deserializeJson() failed on profile: ");
    DEBUG_PRINTLN(errorText);
    return false;
  }
  return true;
}

// Persist doc back over filename via a temp-file swap so a write that fails
// partway cannot corrupt the existing profile.
static bool writeProfileDocument(const String &filename, JsonDocument &doc)
{
  String tempFilename = filename + ".tmp";
  ACTIVE_FS.remove(tempFilename.c_str());
  File file = ACTIVE_FS.open(tempFilename.c_str(), FILE_WRITE);
  if (!file)
  {
    setSdReadError(sdFilenameError("err_could_not_write_profile_file", tempFilename.c_str()));
    DEBUG_PRINT("Failed to create profile temp file: ");
    DEBUG_PRINTLN(tempFilename);
    return false;
  }

  bool written = serializeJsonPretty(doc, file) > 0;
  file.flush();
  file.close();
  if (!written)
  {
    ACTIVE_FS.remove(tempFilename.c_str());
    setSdReadError(sdFilenameError("err_could_not_write_profile_file", filename.c_str()));
    DEBUG_PRINTLN("Failed to write profile file");
    return false;
  }

  if (!replaceFileWithTemp(filename, tempFilename))
  {
    ACTIVE_FS.remove(tempFilename.c_str());
    setSdReadError(sdFilenameError("err_could_not_replace_profile_file", filename.c_str()));
    DEBUG_PRINT("Failed to replace profile file: ");
    DEBUG_PRINTLN(filename);
    return false;
  }

  return true;
}

bool saveProfileTargetWeight(const char *profileName, float targetWeight)
{
  FilesystemLockGuard filesystemGuard;
  if (!filesystemGuard || isWebFileUploadActive() || !activeFilesystemAvailable())
  {
    return false;
  }
  String filename = profileFilename(profileName);
  // Calibration dispenses fixed revolutions and has no target-weight field.
  // Adding general.targetWeight would invalidate its strict two-field schema.
  if (isCalibrationProfileFile(filename.c_str()))
  {
    return true;
  }
  JsonDocument doc;
  if (!loadProfileDocument(filename, doc))
  {
    return false;
  }

  JsonObject general = doc["general"].as<JsonObject>();
  char targetWeightText[32];
  formatWeight(targetWeightText, sizeof(targetWeightText), targetWeight);
  if (general.isNull())
  {
    general = doc["general"].to<JsonObject>();
  }
  general["targetWeight"] = serialized(targetWeightText);

  return writeProfileDocument(filename, doc);
}

bool isValidProfileFile(const char *filename)
{
  FilesystemLockGuard filesystemGuard;
  if (!filesystemGuard || isWebFileUploadActive() || !activeFilesystemAvailable())
  {
    return false;
  }
  File file = ACTIVE_FS.open(filename);
  if (!file)
  {
    return false;
  }
  if (file.isDirectory())
  {
    file.close();
    return false;
  }

  JsonDocument doc;
  DeserializationError error = deserializeJson(doc, file);
  file.close();
  if (error || !doc.is<JsonObject>())
  {
    return false;
  }

  return loadProfileEntries(doc.as<JsonObject>(), filename, NULL, config.motorStepsPerRev, false);
}

String nextCalibrationProfileName()
{
  for (int i = 1; i <= PROFILE_LIST_MAX; i++)
  {
    char profileName[16];
    snprintf(profileName, sizeof(profileName), "powder_%d", i);
    String filename = "/profiles/" + String(profileName) + ".txt";
    if (!ACTIVE_FS.exists(filename.c_str()))
    {
      return String(profileName);
    }
  }

  return "";
}

static bool roundProfileSteps(double exactSteps, long &steps)
{
  if (!isfinite(exactSteps) || (exactSteps < 0.0) || (exactSteps > (double)LONG_MAX))
  {
    return false;
  }
  steps = max(5L, lround(exactSteps));
  return true;
}

static bool populateCalibrationTrickleMap(JsonDocument &doc, float weightPerRev, int profileRpm,
                                          float trickleMapLimitFactor)
{
  const float diffWeights[8] = {1.929, 0.965, 0.482, 0.241, 0.121, 0.060, 0.030, 0.000};
  const size_t diffWeightsCount = sizeof(diffWeights) / sizeof(diffWeights[0]);
  const int measurements[8] = {2, 2, 5, 5, 10, 10, 15, 20};
  JsonArray trickleMap = doc["trickleMap"].to<JsonArray>();
  for (int i = 0; i < diffWeightsCount; i++)
  {
    long steps = 5;
    if ((weightPerRev > 0.0) &&
        !roundProfileSteps(((diffWeights[i] * (double)config.motorStepsPerRev) / weightPerRev) *
                               trickleMapLimitFactor, steps))
    {
      return false;
    }

    JsonObject profileEntry = trickleMap.add<JsonObject>();
    profileEntry["diffWeight"] = serialized(weightToString(diffWeights[i]));
    profileEntry["measurements"] = measurements[i];
    JsonObject stepper = profileEntry["stepper"].to<JsonObject>();
    stepper["id"] = 1;
    stepper["steps"] = steps;
    stepper["rpm"] = profileRpm;
    stepper["reverse"] = false;
  }
  return true;
}


bool createProfileFromCalibration(float calibrationWeight, String &profileName)
{
  FilesystemLockGuard filesystemGuard;
  if (!filesystemGuard || isWebFileUploadActive() || !activeFilesystemAvailable())
  {
    return false;
  }
  if (calibrationWeight <= 0.0)
  {
    updateDisplayLog(langText("msg_calibration_weight_invalid"), true);
    return false;
  }

  // The profile list (and selection) is capped at PROFILE_LIST_MAX total
  // profiles, so refuse to create another one that would never show up or be
  // auto-selected once that limit is reached.
  refreshProfileList();
  if (profileListCount >= PROFILE_LIST_MAX)
  {
    updateDisplayLog(langText("msg_no_free_profile_name"), true);
    return false;
  }

  profileName = nextCalibrationProfileName();
  if (profileName.length() <= 0)
  {
    updateDisplayLog(langText("msg_no_free_profile_name"), true);
    return false;
  }

  String infoText = String(langText("status_creating_profile")) + profileName;
  updateDisplayLog(infoText, true);

  // weightPerRev is the dispensed weight per full motor revolution. The
  // calibration throw runs config.profileSteps[0] steps (calibrate profile),
  // so the number of revolutions depends on config.motorStepsPerRev. With the
  // defaults (20000 steps / 200 steps-per-rev) this resolves to 100 revolutions.
  long calibrationSteps = config.profileSteps[0];
  if (calibrationSteps <= 0)
  {
    calibrationSteps = 20000;
  }
  double calibrationRevolutions = (double)calibrationSteps / (double)config.motorStepsPerRev;
  const float weightPerRev = calibrationRevolutions > 0.0
                                ? (float)(calibrationWeight / calibrationRevolutions)
                                : calibrationWeight;
  int profileRpm = config.profileRpm[0];
  if (profileRpm <= 0)
  {
    profileRpm = 200;
  }

  JsonDocument doc;
  JsonObject general = doc["general"].to<JsonObject>();
  general["targetWeight"] = serialized(weightToString(config.targetWeight));
  general["tolerance"] = serialized(weightToString(0.0f));
  general["alarmThreshold"] = serialized(weightToString(1.0f));
  general["weightGap"] = serialized(weightToString(1.0f));
  general["trickleMapLimitFactor"] = serialized(weightToString(DEFAULT_TRICKLE_MAP_LIMIT_FACTOR));
  general["bulkStepper"] = 1;
  general["startAtZero"] = false;
  general["sessionCounter"] = false;
  general["measurements"] = config.profileGeneralMeasurements > 0 ? config.profileGeneralMeasurements : 20;

  JsonObject stepperMap = doc["stepper"].to<JsonObject>();
  JsonObject stepper1 = stepperMap["1"].to<JsonObject>();
  stepper1["enabled"] = true;
  stepper1["weightPerRev"] = serialized(weightToString(weightPerRev));
  stepper1["rpm"] = profileRpm;
  JsonObject stepper2 = stepperMap["2"].to<JsonObject>();
  stepper2["enabled"] = config.profileStepperEnabled[2];
  stepper2["weightPerRev"] = serialized(weightToString(config.profileStepperWeightPerRev[2] > 0.0 ? config.profileStepperWeightPerRev[2] : 10.0));
  stepper2["rpm"] = config.profileStepperRpm[2] > 0 ? config.profileStepperRpm[2] : 200;

  if (!populateCalibrationTrickleMap(doc, weightPerRev, profileRpm, DEFAULT_TRICKLE_MAP_LIMIT_FACTOR))
  {
    setSdReadError(langText("err_invalid_profile_values"));
    return false;
  }

  if (!ACTIVE_FS.exists("/profiles") && !ACTIVE_FS.mkdir("/profiles"))
  {
    updateDisplayLog(langText("msg_profiles_folder_failed"), true);
    return false;
  }

  String filename = "/profiles/" + profileName + ".txt";
  String tempFilename = filename + ".tmp";
  infoText = String(langText("status_writing_profile")) + profileName;
  updateDisplayLog(infoText, true);
  ACTIVE_FS.remove(tempFilename.c_str());
  File file = ACTIVE_FS.open(tempFilename.c_str(), FILE_WRITE);
  if (!file)
  {
    updateDisplayLog(langText("msg_profile_file_create_failed"), true);
    return false;
  }

  bool written = serializeJsonPretty(doc, file) > 0;
  file.flush();
  file.close();
  if (!written)
  {
    ACTIVE_FS.remove(tempFilename.c_str());
    updateDisplayLog(langText("msg_profile_file_write_failed"), true);
    return false;
  }
  if (!replaceFileWithTemp(filename, tempFilename))
  {
    ACTIVE_FS.remove(tempFilename.c_str());
    updateDisplayLog(langText("msg_profile_file_write_failed"), true);
    return false;
  }

  infoText = langText("status_refresh_profile_list");
  updateDisplayLog(infoText, true);
  refreshProfileList();
  for (int i = 0; i < profileListCount; i++)
  {
    if (strcmp(profileList[i], profileName.c_str()) == 0)
    {
      setProfile(i);
      // setProfile() defers config saves; persist the freshly created profile
      // as the active one so it survives a reboot without a run in between.
      profileSelectionUnsaved = !saveConfiguration("/config.txt", config);
      break;
    }
  }

  updateDisplayLog(String(langText("status_profile_created")) + profileName, true);
  return true;
}

// Apply the entire tuning session to one document and commit it once.
// Keep map positions stable so edits made before switching modes still refer
// to the same entries. Explicit step edits override weight/factor recalculation.
bool tuneProfileValues(const char *profileName, float weightPerRev, float trickleMapLimitFactor,
                       const int *measurements, const long *steps, int count)
{
  FilesystemLockGuard filesystemGuard;
  if (!filesystemGuard || isWebFileUploadActive() || !activeFilesystemAvailable())
  {
    return false;
  }
  if (!measurements || !steps || count <= 0 || count > PROFILE_MAX_ENTRIES ||
      !isfinite(weightPerRev) || weightPerRev <= 0.0 ||
      !isfinite(trickleMapLimitFactor) ||
      trickleMapLimitFactor < MIN_TRICKLE_MAP_LIMIT_FACTOR ||
      trickleMapLimitFactor > MAX_TRICKLE_MAP_LIMIT_FACTOR)
  {
    return false;
  }
  String filename = profileFilename(profileName);
  JsonDocument doc;
  if (!loadProfileDocument(filename, doc))
  {
    return false;
  }
  JsonArray trickleMap = doc["trickleMap"].as<JsonArray>();
  if (trickleMap.isNull())
  {
    setSdReadError(sdFilenameError("err_profile_missing_map", filename.c_str()));
    return false;
  }
  if (trickleMap.size() < (size_t)count)
  {
    setSdReadError(sdFilenameError("err_invalid_profile_values", filename.c_str()));
    return false;
  }
  // Compare at the displayed precision, avoiding float rounding changes when
  // Save is pressed without editing weight/rev.
  bool weightChanged = weightToString(weightPerRev) !=
                       weightToString(config.profileStepperWeightPerRev[1]);
  bool limitFactorChanged = weightToString(trickleMapLimitFactor) !=
                            weightToString(config.profileTrickleMapLimitFactor);
  if (weightChanged)
  {
    doc["stepper"]["1"]["weightPerRev"] = serialized(weightToString(weightPerRev));
  }
  if (limitFactorChanged)
  {
    doc["general"]["trickleMapLimitFactor"] = serialized(weightToString(trickleMapLimitFactor));
  }
  for (int i = 0; i < count; i++)
  {
    JsonObject entry = trickleMap[i].as<JsonObject>();
    if (!hasRequiredProfileFields(entry) || measurements[i] < 0 || steps[i] <= 0)
    {
      setSdReadError(sdProfileEntryError("err_invalid_profile_values", filename.c_str(), i + 1));
      return false;
    }
    if (measurements[i] != config.profileMeasurements[i])
    {
      entry["measurements"] = measurements[i];
    }
    if (steps[i] != config.profileSteps[i])
    {
      entry["stepper"]["steps"] = steps[i];
    }
    else if ((weightChanged || limitFactorChanged) && config.profileStepper[i] == 1)
    {
      // Same fine-throw formula as calibration, applied to existing entries.
      long recalculatedSteps = 0;
      if ((weightPerRev <= 0.0) ||
          !roundProfileSteps(((config.profileDiffWeight[i] *
                               (double)config.motorStepsPerRev) / weightPerRev) * trickleMapLimitFactor,
                             recalculatedSteps))
      {
        setSdReadError(sdProfileEntryError("err_invalid_profile_values", filename.c_str(), i + 1));
        return false;
      }
      entry["stepper"]["steps"] = recalculatedSteps;
    }
  }
  return writeProfileDocument(filename, doc);
}

void scanProfileDirectory(const char *directory, byte &profileCounter, byte &invalidProfileCounter, String &invalidProfiles)
{
  File root = ACTIVE_FS.open(directory);
  if (!root)
  {
    DEBUG_PRINTLN("Failed to open directory");
    return;
  }
  if (!root.isDirectory())
  {
    DEBUG_PRINTLN("Not a directory");
    root.close();
    return;
  }

  File file = root.openNextFile();

  while (file)
  {
    if (profileCounter >= PROFILE_LIST_MAX)
    {
      file.close();
      break;
    }
    if (file.isDirectory())
    {
      DEBUG_PRINT("  DIR : ");
      DEBUG_PRINTLN(file.name());
    }
    else
    {
      String fileName = String(file.name());
      int slashIndex = fileName.lastIndexOf('/');
      if (slashIndex >= 0)
      {
        fileName = fileName.substring(slashIndex + 1);
      }
      bool isProfileCandidate = !isMacMetadataFilename(fileName.c_str()) &&
                                fileName.endsWith(".txt") &&
                                (fileName.indexOf(".cor") == -1);
      if (isProfileCandidate && isValidProfileFile(file.path()))
      {
        String filename = fileName;
        filename.replace(".txt", "");
        bool duplicate = false;
        for (int i = 0; i < profileCounter; i++)
        {
          if (strcmp(profileList[i], filename.c_str()) == 0)
          {
            duplicate = true;
            break;
          }
        }
        if (!duplicate)
        {
          strlcpy(profileList[profileCounter], filename.c_str(), PROFILE_NAME_LEN);
          profileCounter++;
        }
      }
      else if (isProfileCandidate)
      {
        updateDisplayLog(String(langText("status_invalid_profile_ignored")) + fileName);
        invalidProfileCounter++;
        if (invalidProfileCounter <= 4)
        {
          invalidProfiles += "\n";
          invalidProfiles += fileName;
        }
      }

      DEBUG_PRINT("  FILE: ");
      DEBUG_PRINT(file.name());
      DEBUG_PRINT("  SIZE: ");
      DEBUG_PRINTLN(file.size());
    }
    file.close();
    file = root.openNextFile();
  }

  root.close();
}

static void recoverProfileDirectoryReplacements(const char *directory)
{
  File root = ACTIVE_FS.open(directory);
  if (!root || !root.isDirectory())
  {
    root.close();
    return;
  }

  File file = root.openNextFile();
  while (file)
  {
    if (!file.isDirectory())
    {
      String backupPath = file.path();
      if (backupPath.endsWith(".txt.bak"))
      {
        file.close();
        String targetPath = backupPath.substring(0, backupPath.length() - 4);
        if (ACTIVE_FS.exists(targetPath.c_str()))
        {
          ACTIVE_FS.remove(backupPath.c_str());
        }
        else
        {
          ACTIVE_FS.rename(backupPath.c_str(), targetPath.c_str());
        }
      }
      else
      {
        file.close();
      }
    }
    else
    {
      file.close();
    }
    file = root.openNextFile();
  }
  root.close();
}

void refreshProfileList()
{
  profileListCount = 0;

  FilesystemLockGuard filesystemGuard;
  if (!filesystemGuard || isWebFileUploadActive() || !activeFilesystemAvailable())
  {
    return;
  }

  byte profileCounter = 0;
  byte invalidProfileCounter = 0;
  String invalidProfiles = "";

  if (ACTIVE_FS.exists("/profiles"))
  {
    recoverProfileDirectoryReplacements("/profiles");
    scanProfileDirectory("/profiles", profileCounter, invalidProfileCounter, invalidProfiles);
  }

  profileListCount = profileCounter;
  DEBUG_PRINT("  profileListCount: ");
  DEBUG_PRINTLN(profileListCount);

  updateDisplayLog(String(langText("status_search_profiles")) + " " + String(profileListCount) + " / " + String(PROFILE_LIST_MAX));

  for (int i = 0; i < profileListCount; i++)
  {
    DEBUG_PRINTLN(profileList[i]);
  }
  if (invalidProfileCounter > 0)
  {
    String message = langText("msg_invalid_profiles_found");
    message += invalidProfiles;
    if (invalidProfileCounter > 4)
    {
      message += "\n...";
    }
    message += langText("msg_invalid_profiles_ignored");
    // refreshProfileList() is also called from LVGL and WebServer callbacks.
    // Never pump lv_timer_handler() recursively or hold an HTTP request open
    // waiting for a touchscreen acknowledgement.
    errorBox(message, false);
  }
}

bool saveConfiguration(const char *filename, const Config &config)
{
  FilesystemLockGuard filesystemGuard;
  if (!filesystemGuard || isWebFileUploadActive() || !activeFilesystemAvailable())
  {
    updateDisplayLog(langText("status_saving_config_failed"));
    return false;
  }
  // The completion counter is written by the loop task. Snapshot it under the
  // same lock used by that writer, then mark exactly that value as persisted
  // after the file replacement. A completion during file I/O remains dirty and
  // will be saved by the next stop instead of being mistaken for saved data.
  long totalCountSnapshot;
  portENTER_CRITICAL(&tricklerStateMux);
  totalCountSnapshot = config.totalCount;
  portEXIT_CRITICAL(&tricklerStateMux);

  String targetFilename(filename);
  String tempFilename = targetFilename + ".tmp";
  ACTIVE_FS.remove(tempFilename.c_str());

  File file = ACTIVE_FS.open(tempFilename.c_str(), FILE_WRITE);
  if (!file)
  {
    Serial.println(F("Failed to create file"));
    updateDisplayLog(langText("status_saving_config_failed"));
    return false;
  }

  JsonDocument doc;
  doc["wifi"]["enabled"] = config.wifiEnabled;
  doc["wifi"]["ssid"] = config.wifiSsid;
  doc["wifi"]["psk"] = config.wifiPsk;
  doc["wifi"]["ipStatic"] = config.wifiIpStatic;
  doc["wifi"]["ipGateway"] = config.wifiIpGateway;
  doc["wifi"]["ipSubnet"] = config.wifiIpSubnet;
  doc["wifi"]["ipDns"] = config.wifiIpDns;
  doc["scale"]["protocol"] = config.scaleProtocol;
  doc["scale"]["customCode"] = config.scaleCustomCode;
  doc["scale"]["baud"] = config.scaleBaud;
  doc["stepper"]["stepsPerRev"] = config.motorStepsPerRev;
  doc["activeProfile"] = config.profileName;
  doc["beeper"] = config.beeper;
  doc["language"] = config.language;
  doc["display"]["rotate180"] = config.displayRotate180;
  doc["totalCounter"]["enable"] = config.totalCounterEnable;
  doc["totalCounter"]["count"] = totalCountSnapshot;
  doc["firmwareUpdate"]["check"] = config.fwUpdateCheck;

  // Serialize JSON to file
  bool written = serializeJsonPretty(doc, file) > 0;
  file.flush();
  file.close();
  if (!written)
  {
    DEBUG_PRINTLN("Failed to write to file");
    ACTIVE_FS.remove(tempFilename.c_str());
    updateDisplayLog(langText("status_saving_config_failed"));
    return false;
  }

  if (!replaceFileWithTemp(targetFilename, tempFilename))
  {
    DEBUG_PRINTLN("Failed to replace configuration file");
    ACTIVE_FS.remove(tempFilename.c_str());
    updateDisplayLog(langText("status_saving_config_failed"));
    return false;
  }

  portENTER_CRITICAL(&tricklerStateMux);
  persistedTotalCount = totalCountSnapshot;
  portEXIT_CRITICAL(&tricklerStateMux);
  return true;
}

// Prints the content of a file to the Serial
#if DEBUG
void printFile(const char *filename)
{
  // Open file for reading
  File file = ACTIVE_FS.open(filename);

  DEBUG_PRINTLN(filename);

  if (!file)
  {
    DEBUG_PRINTLN("Failed to read file");
    return;
  }

  // Extract each characters by one by one
  while (file.available())
  {
    DEBUG_PRINT((char)file.read());
  }
  DEBUG_PRINTLN();

  // Close the file
  file.close();
}
#endif

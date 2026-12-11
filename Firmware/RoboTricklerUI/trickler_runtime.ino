bool isTricklerRunning()
{
  TricklerState state = getTricklerState();
  return (state == TRICKLER_RUNNING) || (state == TRICKLER_FINISHED);
}

bool isTricklerFinished()
{
  return getTricklerState() == TRICKLER_FINISHED;
}

bool isCalibrationProfilePromptPending()
{
  return getTricklerState() == TRICKLER_CALIBRATION_PROMPT;
}

// Weight comparisons run directly on floats. IEEE-754 ordering is already exact,
// so >=/<=/< need no scaling; the only care is that two values which would render
// identically (within half a WEIGHT_RESOLUTION step) count as equal. fabsf() gives
// that tolerance, and isgreaterequal()/islessequal()/isless() are the standard
// NaN-quiet <math.h> comparison macros (a NaN weight compares false, never traps),
// which is exactly why the old scale-to-integer trick is unnecessary.
static bool weightsEqual(float a, float b)
{
  return fabsf(a - b) < WEIGHT_EPSILON;
}

static bool weightIsZero(float value)
{
  return weightsEqual(value, 0.0f);
}

static bool weightAtOrAbove(float value, float threshold)
{
  return isgreaterequal(value, threshold - WEIGHT_EPSILON);
}

static bool weightAtOrBelow(float value, float threshold)
{
  return islessequal(value, threshold + WEIGHT_EPSILON);
}

static bool weightBelow(float value, float threshold)
{
  return isless(value, threshold - WEIGHT_EPSILON);
}

TricklerState getTricklerState()
{
  portENTER_CRITICAL(&tricklerStateMux);
  TricklerState state = tricklerState;
  portEXIT_CRITICAL(&tricklerStateMux);
  return state;
}

void getTricklerRuntimeSnapshot(TricklerState &state, float &currentWeight)
{
  portENTER_CRITICAL(&tricklerStateMux);
  state = tricklerState;
  currentWeight = weight;
  portEXIT_CRITICAL(&tricklerStateMux);
}

// The unit is written by the scale reader and read by the web server task, so
// copy it under the same lock as the weight it belongs to. The stored suffix
// carries a leading space for the display (" g", " gn"); callers get it bare.
void getScaleUnitSnapshot(char *unit, size_t unitSize)
{
  char suffix[WEIGHT_UNIT_LEN];
  portENTER_CRITICAL(&tricklerStateMux);
  strlcpy(suffix, weightUnit, sizeof(suffix));
  portEXIT_CRITICAL(&tricklerStateMux);
  strlcpy(unit, (suffix[0] == ' ') ? suffix + 1 : suffix, unitSize);
}

void setScaleUnit(const char *unit)
{
  portENTER_CRITICAL(&tricklerStateMux);
  strlcpy(weightUnit, unit, sizeof(weightUnit));
  portEXIT_CRITICAL(&tricklerStateMux);
}

void setRuntimeWeight(float currentWeight)
{
  portENTER_CRITICAL(&tricklerStateMux);
  weight = currentWeight;
  portEXIT_CRITICAL(&tricklerStateMux);
}

void setTricklerState(TricklerState state)
{
  portENTER_CRITICAL(&tricklerStateMux);
  tricklerState = state;
  portEXIT_CRITICAL(&tricklerStateMux);
}

bool transitionTricklerState(TricklerState expected, TricklerState state)
{
  bool changed = false;
  portENTER_CRITICAL(&tricklerStateMux);
  if (tricklerState == expected)
  {
    tricklerState = state;
    changed = true;
  }
  portEXIT_CRITICAL(&tricklerStateMux);
  return changed;
}

static bool canStartFirstThrowAtCurrentWeight()
{
  if (config.profileStartAtZero)
  {
    return weightIsZero(weight);
  }
  return weightAtOrAbove(weight, 0.0f);
}

static long calculateStepperStepsForWeight(double remainingWeight, double weightPerRev, double *outWeight)
{
  if (outWeight != NULL)
  {
    *outWeight = 0.0;
  }
  if ((remainingWeight <= 0.0) || (weightPerRev <= 0.0))
  {
    return 0;
  }

  double exactSteps = remainingWeight * ((double)config.motorStepsPerRev / weightPerRev);
  if ((exactSteps <= 0.0) || (exactSteps > 2147483647.0))
  {
    return 0;
  }

  long steps = (long)exactSteps;
  if (outWeight != NULL)
  {
    *outWeight = ((double)steps * weightPerRev) / (double)config.motorStepsPerRev;
  }
  return steps;
}

static void updateDeltaLabel(double trickleWeight)
{
  double deltaWeight = (double)config.targetWeight - (double)weight;
  char deltaText[48];
  snprintf(deltaText, sizeof(deltaText), "Delta: %.*f - %.*f",
           WEIGHT_DECIMALS, deltaWeight,
           WEIGHT_DECIMALS, trickleWeight);
  setLabelText(ui_LabelAddWeightCycle, deltaText);
}

static bool runBulkStepperMove(String &infoText, uint32_t runId)
{
  // The optional bulk move removes most remaining weight first; profile steps
  // then handle the fine approach to target.
  double remainingWeight = (double)config.targetWeight - (double)weight - (double)config.profileWeightGap;
  if (remainingWeight <= 0.0)
  {
    return true;
  }

  int stepperNum = config.profileBulkStepper;
  if ((stepperNum < 1) || (stepperNum > 2))
  {
    return false;
  }

  if (!config.profileStepperEnabled[stepperNum])
  {
    return true;
  }

  int rpm = config.profileStepperRpm[stepperNum];
  if (rpm <= 0)
  {
    rpm = 200;
  }

  double dispensedWeight = 0.0;
  long stepsToMove = calculateStepperStepsForWeight(remainingWeight, config.profileStepperWeightPerRev[stepperNum], &dispensedWeight);
  if (stepsToMove <= 0)
  {
    return true;
  }

  updateDeltaLabel(dispensedWeight);
  setStepperRpm(stepperNum, rpm);
  if (!step(stepperNum, stepsToMove, false, runId))
  {
    return false;
  }
  remainingWeight -= dispensedWeight;
  if (remainingWeight < 0.0)
  {
    remainingWeight = 0.0;
  }

  infoText += "B";
  infoText += String(stepperNum);
  infoText += " ST";
  infoText += String(stepsToMove);
  infoText += " ";

  return true;
}

void startCalibrationProfilePrompt()
{
  if (!stopRunningTricklerInState(TRICKLER_CALIBRATION_PROMPT))
  {
    return;
  }
  calibrationProfilePromptTime = millis();
  measurementCount = config.profileGeneralMeasurements;
  weightCounter = 0;
  newWeightData = false;
}

void handleCalibrationProfilePrompt()
{
  // After running the calibration throw, wait for a fresh scale read before
  // offering to generate a powder profile from the measured weight.
  if (!isCalibrationProfilePromptPending())
  {
    return;
  }

  readWeight();

  if (newWeightData && (lastScaleWeightReadTime > calibrationProfilePromptTime))
  {
    newWeightData = false;
    weightCounter = 0;
    if (confirmBox(String(langText("msg_create_profile_prompt")) + weightToString(weight) + " gn", UI_FONT_LARGE, lv_color_hex(0xFFFFFF), UI_SYMBOL_CREATE))
    {
      String profileName = "";
      if (createProfileFromCalibration(weight, profileName))
      {
        successBox(String(langText("msg_profile_created")) + profileName + ".txt", true);
      }
      else
      {
        errorBox(langText("msg_create_profile_failed"), true);
      }
    }
    setTricklerState(TRICKLER_IDLE);
  }
}

bool isCalibrationProfile()
{
  return strcmp(config.profileName, CALIBRATE_PROFILE_NAME) == 0;
}

static void handleOverTrickle()
{
  if (!stopRunningTricklerInState(TRICKLER_IDLE))
  {
    return;
  }
  setLabelTextColor(ui_LabelTricklerWeight, 0xFF0000);
  beep("done");
  delay(250);
  beep("done");
  delay(250);
  beep("done");
  String messageText = langText("msg_over_trickle");
  if (config.profileSessionCounter)
  {
    messageText += String(sessionCount);
  }
  messageBox(messageText, UI_FONT_LARGE, lv_color_hex(0xFF0000), true);
}

static void handleTargetReached(bool weightWithinTolerance)
{
  setLabelTextColor(ui_LabelTricklerWeight, weightWithinTolerance ? 0x00FF00 : 0xFFFF00);

  if ((getTricklerState() == TRICKLER_RUNNING) &&
      weightAtOrAbove(weight, config.targetWeight + config.profileAlarmThreshold) &&
      (config.profileAlarmThreshold > 0))
  {
    handleOverTrickle();
    measurementCount = 0;
    return;
  }

  bool completedNow = false;
  bool incrementedSession = false;
  int completedSessionCount = 0;
  portENTER_CRITICAL(&tricklerStateMux);
  if (tricklerState == TRICKLER_RUNNING)
  {
    if (config.totalCounterEnable)
    {
      config.totalCount++;
    }
    if (config.profileSessionCounter && weightWithinTolerance)
    {
      sessionCount++;
      incrementedSession = true;
      completedSessionCount = sessionCount;
    }
    tricklerState = TRICKLER_FINISHED;
    completedNow = true;
  }
  portEXIT_CRITICAL(&tricklerStateMux);

  if (!completedNow)
  {
    return;
  }

  beep("done");
  if (incrementedSession)
  {
    updateDisplayLog(String(langText("status_done")) + langText("status_count") + String(completedSessionCount), true);
  }
  else
  {
    updateDisplayLog(langText("status_done"), true);
  }
  measurementCount = 0;
}

static int selectProfileStep()
{
  int profileStep = config.profileEntryCount - 1;
  for (int i = 0; i < config.profileEntryCount; i++)
  {
    if (weightAtOrBelow(weight, config.targetWeight - config.profileDiffWeight[i]))
    {
      profileStep = i;
      break;
    }
  }
  return profileStep;
}

static void updateTricklePlanLabel(int profileStep, byte stepperNum)
{
  if ((profileStep < 0) || (profileStep >= config.profileEntryCount) ||
      (stepperNum < 1) || (stepperNum > 2) ||
      (config.motorStepsPerRev <= 0) ||
      (config.profileStepperWeightPerRev[stepperNum] <= 0.0))
  {
    setLabelText(ui_LabelAddWeightCycle, "Delta: -- - --");
    return;
  }

  double trickleWeight = (fabs((double)config.profileSteps[profileStep]) *
                          config.profileStepperWeightPerRev[stepperNum]) /
                         (double)config.motorStepsPerRev;
  updateDeltaLabel(trickleWeight);
}

void updateActiveProfileStepCounterDisplay(int actualWeightCounter)
{
  if ((activeProfileStep < 0) ||
      (activeProfileStep >= config.profileEntryCount) ||
      (getTricklerState() != TRICKLER_RUNNING) ||
      (measurementCount != config.profileMeasurements[activeProfileStep]))
  {
    return;
  }

  char infoLine[64];
  snprintf(infoLine,
           sizeof(infoLine),
           "W%.*f ST%ld RPM%d M%d/%d",
           WEIGHT_DECIMALS,
           config.profileDiffWeight[activeProfileStep],
           config.profileSteps[activeProfileStep],
           config.profileRpm[activeProfileStep],
           config.profileMeasurements[activeProfileStep],
           actualWeightCounter);
  updateDisplayLog(infoLine, true);
}

static bool runProfileStep(bool calibrationProfile, int actualWeightCounter, uint32_t runId)
{
  if (config.profileEntryCount <= 0)
  {
    updateDisplayLog(langText("status_invalid_profile"), true);
    stopTrickler();
    return false;
  }

  int profileStep = selectProfileStep();
  activeProfileStep = profileStep;
  byte stepperNum = config.profileStepper[profileStep];
  if ((stepperNum < 1) || (stepperNum > 2))
  {
    updateDisplayLog(langText("status_invalid_stepper"), true);
    stopTrickler();
    return false;
  }
  updateTricklePlanLabel(profileStep, stepperNum);

  // setStepperRpm() is a plain assignment that step() reads, so set it every
  // step. A cached "if changed" guard would go stale after the bulk move (which
  // calls setStepperRpm directly) and could run a fine step at the bulk RPM.
  setStepperRpm(stepperNum, config.profileRpm[profileStep]);
  bool reverse = (config.profileReverseMask & (uint16_t)(1U << profileStep)) != 0;
  if (!step(stepperNum, config.profileSteps[profileStep], reverse, runId))
  {
    return false;
  }

  measurementCount = config.profileMeasurements[profileStep];

  if (calibrationProfile)
  {
    startCalibrationProfilePrompt();
    return true;
  }

  updateActiveProfileStepCounterDisplay(actualWeightCounter);
  return true;
}

static void handleProfileRunning(bool calibrationProfile, int actualWeightCounter)
{
  uint32_t runId = getStepperRunId();
  if (!isStepperRunCurrent(runId))
  {
    return;
  }
  if (weightBelow(weight, 0.0f) || (firstProfileMovePending && !canStartFirstThrowAtCurrentWeight()))
  {
    if (config.profileStartAtZero)
    {
      updateDisplayLog(langText("status_waiting_zero"), true);
    }
    return;
  }

  updateDisplayLog(langText("status_running"), true);
  setLabelTextColor(ui_LabelTricklerWeight, 0xFFFFFF);

  DEBUG_PRINTLN("Profile Running");
  if (firstProfileMovePending)
  {
    firstProfileMovePending = false;
    String infoText = "";
    infoText.reserve(48);
    if (!runBulkStepperMove(infoText, runId))
    {
      if (!isStepperRunCurrent(runId))
      {
        return;
      }
      updateDisplayLog(langText("status_bulk_failed"), true);
      stopTrickler();
      return;
    }
    if (!isStepperRunCurrent(runId))
    {
      return;
    }
    if (infoText.length() > 0)
    {
      if (calibrationProfile)
      {
        startCalibrationProfilePrompt();
        return;
      }
      measurementCount = config.profileGeneralMeasurements;
      updateDisplayLog(infoText, true);
      return;
    }
  }

  runProfileStep(calibrationProfile, actualWeightCounter, runId);
}

static void handleNewWeight()
{
  // Weight reads drive the state machine: finish on target, otherwise choose
  // the next profile step and motor movement.
  newWeightData = false;
  int actualWeightCounter = weightCounter;
  weightCounter = 0;

  if (weightAtOrBelow(weight, 0.0f))
  {
    firstProfileMovePending = true;
    measurementCount = config.profileGeneralMeasurements;
  }

  bool calibrationProfile = isCalibrationProfile();

  DEBUG_PRINT("Weight: ");
  DEBUG_PRINTLN(weight);
  DEBUG_PRINT("TargetWeight: ");
  DEBUG_PRINTLN(String((config.targetWeight - config.profileTolerance), 5));
  DEBUG_PRINTLN(String((config.targetWeight + config.profileTolerance), 5));
  DEBUG_PRINT("profileAlarmThreshold: ");
  DEBUG_PRINTLN(String((config.targetWeight + config.profileAlarmThreshold), 5));

  if (!calibrationProfile &&
      weightAtOrAbove(weight, config.targetWeight - config.profileTolerance) &&
      weightAtOrAbove(weight, 0.0f))
  {
    handleTargetReached(weightAtOrBelow(weight, config.targetWeight + config.profileTolerance));
  }

  if (getTricklerState() == TRICKLER_RUNNING)
  {
    handleProfileRunning(calibrationProfile, actualWeightCounter);
  }

  if (weightAtOrBelow(weight, 0.0f) && isTricklerFinished())
  {
    updateDisplayLog(langText("status_ready"), true);
    setTricklerState(TRICKLER_RUNNING);
  }
}

void handleRunningTrickler()
{
  readWeight();
  if (newWeightData)
  {
    handleNewWeight();
  }
}

void handleIdleWeightRead(uint32_t &readWeightTime)
{
  handleCalibrationProfilePrompt();

  if (millis() - readWeightTime >= IDLE_SCALE_READ_INTERVAL)
  {
    readWeightTime = millis();
    updateDisplayLog(langText("status_get_weight"), true);
    readWeight();
  }
}

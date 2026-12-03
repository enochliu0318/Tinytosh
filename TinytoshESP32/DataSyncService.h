#ifndef DATA_SYNC_SERVICE_H
#define DATA_SYNC_SERVICE_H

#include "structs.h"

class DataSyncService {
public:
    bool isGlobalSyncDue(const Config& config, bool nightModeLatched) const;
    void markGlobalSynced();
    bool isDue(ScreenType screen, const Config& config, bool nightModeLatched) const;
    void markFetched(ScreenType screen);
    void runFullSync(AppState& state);
    void requestFullSync();
    void requestFlightSync();
    void maybeStartBackgroundSync(AppState& state, bool nightModeLatched);

private:
    static const int NIGHT_INTERVAL_MULTIPLIER = 10;
    static const unsigned long RETRY_BACKOFF_MS = 30000;
    static const unsigned long WEATHER_RETRY_INTERVAL_MS = 60000;
    static const unsigned long TIME_RETRY_INTERVAL_MS = 60000;

    FetchTrackers trackers;
    volatile bool weatherRetryPending = false;

    volatile bool isBackgroundSyncRunning = false;
    volatile bool forceFullSyncRequested = false;
    volatile bool forceFlightSyncRequested = false;
    volatile bool activeFullSync = false;
    volatile bool activeFlightSync = false;
    TaskHandle_t backgroundSyncTaskHandle = NULL;
    AppState* activeState = nullptr;
    bool activeNightModeLatched = false;
    volatile unsigned long lastFailedAttempt = 0;
    volatile unsigned long lastTimeSyncAttempt = 0;
    volatile unsigned long lastTimeDependentAttempt = 0;
    volatile bool timeRetryPending = false;

    unsigned long getGlobalIntervalMs(const Config& config, bool nightModeLatched) const;
    bool isFetchDue(unsigned long lastFetch, int customMin, const Config& config, bool nightModeLatched) const;
    bool isFlightFetchDue(const Config& config, bool nightModeLatched) const;
    bool isTimeRetryDue() const;
    bool hasTimeDependentDataDue(const AppState& state) const;
    void markWeatherFetchResult(bool succeeded);
    void markTimeSyncResult(bool succeeded);
    static void setSyncStage(AppState& state, SyncStage stage);
    static void completeSyncStage(AppState& state);

    static void backgroundSyncTaskTrampoline(void* parameter);
    void runBackgroundSyncBody();
};

#endif

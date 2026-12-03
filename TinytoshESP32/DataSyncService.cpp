#include "DataSyncService.h"

#include <Arduino.h>
#include <time.h>
#include <WiFi.h>

#include "AirQualityService.h"
#include "CalendarService.h"
#include "ConfigManager.h"
#include "CryptoService.h"
#include "CurrencyService.h"
#include "DaylightService.h"
#include "DisplayService.h"
#include "FlightService.h"
#include "IssService.h"
#include "MoonService.h"
#include "PopulationService.h"
#include "StockService.h"
#include "TimeService.h"
#include "WeatherService.h"


extern ConfigManager configManager;
extern DisplayService displayService;
extern TimeService timeService;
extern CalendarService calendarService;
extern WeatherService weatherService;
extern AirQualityService airQualityService;
extern DaylightService daylightService;
extern MoonService moonService;
extern IssService issService;
extern FlightService flightService;
extern PopulationService populationService;
extern StockService stockService;
extern CryptoService cryptoService;
extern CurrencyService currencyService;

unsigned long DataSyncService::getGlobalIntervalMs(const Config& config, bool nightModeLatched) const {
    unsigned long multiplier = nightModeLatched ? NIGHT_INTERVAL_MULTIPLIER : 1;
    return config.refresh_interval_min * 60000UL * multiplier;
}

bool DataSyncService::isFetchDue(unsigned long lastFetch, int customMin, const Config& config, bool nightModeLatched) const {
    if (customMin <= 0) {
        return isGlobalSyncDue(config, nightModeLatched);
    }

    unsigned long multiplier = nightModeLatched ? NIGHT_INTERVAL_MULTIPLIER : 1;
    unsigned long intervalMs = (unsigned long)customMin * 60000UL * multiplier;
    return (millis() - lastFetch) > intervalMs;
}

bool DataSyncService::isGlobalSyncDue(const Config& config, bool nightModeLatched) const {
    return (millis() - trackers.lastDataUpdate) > getGlobalIntervalMs(config, nightModeLatched);
}

bool DataSyncService::isFlightFetchDue(const Config& config, bool nightModeLatched) const {
    if (config.custom_flight_int_sec <= 0) {
        return isGlobalSyncDue(config, nightModeLatched);
    }

    unsigned long multiplier = nightModeLatched ? NIGHT_INTERVAL_MULTIPLIER : 1;
    unsigned long intervalMs = (unsigned long)config.custom_flight_int_sec * 1000UL * multiplier;
    return (millis() - trackers.lastFlightFetch) > intervalMs;
}

bool DataSyncService::isTimeRetryDue() const {
    return timeRetryPending && (millis() - lastTimeSyncAttempt) >= TIME_RETRY_INTERVAL_MS;
}

bool DataSyncService::hasTimeDependentDataDue(const AppState& state) const {
    if (!TimeService::isTimeSynced() ||
        (lastTimeDependentAttempt != 0 &&
         millis() - lastTimeDependentAttempt < TIME_RETRY_INTERVAL_MS)) return false;

    time_t now = time(nullptr);
    struct tm timeinfo;
    localtime_r(&now, &timeinfo);
    const int currentYear = timeinfo.tm_year + 1900;
    const int currentYday = timeinfo.tm_yday;
    const Config& config = state.config;

    return (config.show_calendar && config.calendar_show_holidays &&
            state.calendar.last_fetch_year != currentYear) ||
        (config.show_daylight && state.daylight.last_fetch_yday != currentYday) ||
        (config.show_moon && state.moon.last_fetch_yday != currentYday) ||
        (config.show_population && state.population.last_fetch_yday != currentYday);
}

void DataSyncService::markGlobalSynced() {
    trackers.lastDataUpdate = millis();
}

bool DataSyncService::isDue(ScreenType screen, const Config& config, bool nightModeLatched) const {
    switch (screen) {
        case SCREEN_WEATHER:
            if (!config.show_weather) return false;
            if (weatherRetryPending) {
                return (millis() - trackers.lastWeatherFetch) >= WEATHER_RETRY_INTERVAL_MS;
            }
            return config.show_weather && isFetchDue(trackers.lastWeatherFetch, config.custom_weather_int_min, config, nightModeLatched);
        case SCREEN_AIR_QUALITY:
            return config.show_aqi && isFetchDue(trackers.lastAqiFetch, config.custom_aqi_int_min, config, nightModeLatched);
        case SCREEN_ISS:
            return config.show_iss && isFetchDue(trackers.lastIssFetch, config.custom_iss_int_min, config, nightModeLatched);
        case SCREEN_FLIGHT:
            return config.show_flight && isFlightFetchDue(config, nightModeLatched);
        case SCREEN_STOCK:
            return config.show_stock && isFetchDue(trackers.lastStockFetch, config.custom_stock_int_min, config, nightModeLatched);
        case SCREEN_CRYPTO:
            return config.show_crypto && isFetchDue(trackers.lastCryptoFetch, config.custom_crypto_int_min, config, nightModeLatched);
        case SCREEN_CURRENCY:
            return config.show_currency && isFetchDue(trackers.lastCurrencyFetch, config.custom_currency_int_min, config, nightModeLatched);
        default:
            return false;
    }
}

void DataSyncService::markFetched(ScreenType screen) {
    unsigned long now = millis();
    switch (screen) {
        case SCREEN_WEATHER:
            trackers.lastWeatherFetch = now;
            weatherRetryPending = false;
            break;
        case SCREEN_AIR_QUALITY: trackers.lastAqiFetch = now; break;
        case SCREEN_ISS: trackers.lastIssFetch = now; break;
        case SCREEN_FLIGHT: trackers.lastFlightFetch = now; break;
        case SCREEN_STOCK: trackers.lastStockFetch = now; break;
        case SCREEN_CRYPTO: trackers.lastCryptoFetch = now; break;
        case SCREEN_CURRENCY: trackers.lastCurrencyFetch = now; break;
        default: break;
    }
}

void DataSyncService::markWeatherFetchResult(bool succeeded) {
    markFetched(SCREEN_WEATHER);
    weatherRetryPending = !succeeded;
}

void DataSyncService::markTimeSyncResult(bool succeeded) {
    lastTimeSyncAttempt = millis();
    timeRetryPending = !succeeded;
}

void DataSyncService::setSyncStage(AppState& state, SyncStage stage) {
    state.sync_stage = stage;
}

void DataSyncService::completeSyncStage(AppState& state) {
    if (state.sync_completed < UINT8_MAX) {
        state.sync_completed = state.sync_completed + 1;
    }
}

void DataSyncService::requestFullSync() {
    forceFullSyncRequested = true;
    forceFlightSyncRequested = false;
    lastFailedAttempt = 0;
}

void DataSyncService::requestFlightSync() {
    if (!activeFullSync && !forceFullSyncRequested && !activeFlightSync) {
        forceFlightSyncRequested = true;
    }
    lastFailedAttempt = 0;
}

void DataSyncService::runFullSync(AppState& state) {
    Config& config = state.config;

    // 1. Location Detection
    if (config.auto_detect) {
        displayService.showOLEDStatus({"\n", "\n", "Detecting Location...", "\n", "Please wait..."}, true);
        if (timeService.fetchLocationData(config)) {
            Serial.println("Location updated via IP");
        }
    }

    // 2. Sync Time (Depends on Location/Timezone)
    displayService.showOLEDStatus({"\n", "\n", "Syncing Time...", "\n", "Timezone:", config.timezone}, true);
    markTimeSyncResult(timeService.syncNTP(config.timezone));

    const bool timeSynced = TimeService::isTimeSynced();
    struct tm timeinfo = {};
    if (timeSynced) {
        time_t now = time(nullptr);
        localtime_r(&now, &timeinfo);
    }
    int current_year = timeSynced ? timeinfo.tm_year + 1900 : -1;
    int current_yday = timeSynced ? timeinfo.tm_yday : -1;

    // 3. Fetch Calendar (Holidays - Depends on Country (Country Code))
    if (timeSynced && config.show_calendar && config.calendar_show_holidays && state.calendar.last_fetch_year != current_year) {
        displayService.showOLEDStatus({"\n", "\n", "Updating Calendar...", "\n", "Country:", config.country}, true);
        calendarService.fetchHolidays(config.country_code, state.calendar);
    }

    // 4. Fetch Weather (Depends on Lat/Lon)
    if (config.show_weather) {
        displayService.showOLEDStatus({"\n", "\n", "Updating Weather...", "\n", "Location:", config.city}, true);
        String updateTime = TimeService::getCurrentTime(config.time_format);
        bool weatherFetched = weatherService.fetchWeather(config, state.weather, updateTime);
        markWeatherFetchResult(weatherFetched);
    }

    // 5. Fetch Air Quality (Depends on Lat/Lon)
    if (config.show_aqi) {
        displayService.showOLEDStatus({"\n", "\n", "Updating AQI...", "\n", "Location:", config.city}, true);
        airQualityService.fetchAirQuality(config, state.aqi);
        markFetched(SCREEN_AIR_QUALITY);
    }

    // 6. Fetch Daylight (Depends on Lat/Lon)
    if (timeSynced && config.show_daylight && state.daylight.last_fetch_yday != current_yday) {
        displayService.showOLEDStatus({"\n", "\n", "Updating Daylight...", "\n", "Location:", config.city}, true);
        daylightService.fetchDaylight(config, state.daylight);
    }

    // 7. Fetch Moon (Depends on Lat/Lon)
    if (timeSynced && config.show_moon && state.moon.last_fetch_yday != current_yday) {
        displayService.showOLEDStatus({"\n", "\n", "Updating Moon...", "\n", "Location:", config.city}, true);
        moonService.fetchMoon(config, state.moon);
    }

    // 8. Fetch ISS (Independent)
    if (config.show_iss) {
        displayService.showOLEDStatus({"\n", "\n", "Updating ISS...", "\n", "Tracking:", "Space Station"}, true);
        issService.fetchIss(config, state.iss, true);
        markFetched(SCREEN_ISS);
    }

    // 9. Fetch Flight Radar (Depends on Lat/Lon)
    if (config.show_flight) {
        displayService.showOLEDStatus({"\n", "\n", "Updating Flights...", "\n", "Radius:", String(config.flight_radius_nm) + " nm"}, true);
        flightService.fetchFlights(config, state.flight);
        markFetched(SCREEN_FLIGHT);
    }

    // 10. Fetch Population (Depends on Country Code)
    if (timeSynced && config.show_population && state.population.last_fetch_yday != current_yday) {
        String popLoc = (config.pop_show_world && config.pop_show_country && config.country_code != "") ? ("World + " + config.country_code) : (config.pop_show_world ? "World" : config.country_code);
        displayService.showOLEDStatus({"\n", "\n", "Updating Populace...", "\n", "Location:", popLoc}, true);
        populationService.fetchPopulation(config, state.population);
    }

    // 11. Fetch Stocks (Independent)
    if (config.show_stock) {
        for (int i = 0; i < config.stock_count; i++) {
            displayService.showOLEDStatus({"\n", "\n", "Updating Stocks...", "\n", "Stock:", config.stock_symbols[i]}, true);
            stockService.fetchStock(config.stock_symbols[i], state.stocks[i]);
        }
        markFetched(SCREEN_STOCK);
    }

    // 12. Fetch Crypto (Independent)
    if (config.show_crypto) {
        for (int i = 0; i < config.crypto_count; i++) {
            displayService.showOLEDStatus({"\n", "\n", "Updating Crypto...", "\n", "Ticker ID:", String(config.crypto_ids[i])}, true);
            cryptoService.fetchPrice(config.crypto_ids[i], state.cryptos[i]);
        }
        markFetched(SCREEN_CRYPTO);
    }

    // 13. Fetch Currency (Independent)
    if (config.show_currency) {
        for (int i = 0; i < config.currency_count; i++) {
            String baseUpper = String(config.currency_bases[i]);
            baseUpper.toUpperCase();
            String targetUpper = String(config.currency_targets[i]);
            targetUpper.toUpperCase();

            displayService.showOLEDStatus({"\n", "\n", "Updating Currency...", "\n", "Currencies:", baseUpper + " -> " + targetUpper}, true);
            currencyService.fetchRate(config.currency_bases[i], config.currency_targets[i], state.currencies[i]);
        }
        markFetched(SCREEN_CURRENCY);
    }

    displayService.showOLEDStatus({"\n", "\n", "Data Updated", "\n", "\n", "Tinytosh is Ready", "\n", "\n", "Welcome!"}, true);

    // 14. Save Everything
    configManager.saveConfig(config);

    markGlobalSynced();
}

void DataSyncService::maybeStartBackgroundSync(AppState& state, bool nightModeLatched) {
    bool anyScreenDue = forceFullSyncRequested
        || forceFlightSyncRequested
        || isTimeRetryDue()
        || hasTimeDependentDataDue(state)
        || isGlobalSyncDue(state.config, nightModeLatched)
        || isDue(SCREEN_WEATHER, state.config, nightModeLatched)
        || isDue(SCREEN_AIR_QUALITY, state.config, nightModeLatched)
        || isDue(SCREEN_ISS, state.config, nightModeLatched)
        || isDue(SCREEN_FLIGHT, state.config, nightModeLatched)
        || isDue(SCREEN_STOCK, state.config, nightModeLatched)
        || isDue(SCREEN_CRYPTO, state.config, nightModeLatched)
        || isDue(SCREEN_CURRENCY, state.config, nightModeLatched);

    if (!anyScreenDue) return;

    if (lastFailedAttempt != 0 && (millis() - lastFailedAttempt) < RETRY_BACKOFF_MS) return;

    if (!isBackgroundSyncRunning) {
        isBackgroundSyncRunning = true;
        activeState = &state;
        activeNightModeLatched = nightModeLatched;
        activeFullSync = forceFullSyncRequested;
        activeFlightSync = forceFlightSyncRequested && !activeFullSync && state.config.show_flight;
        forceFullSyncRequested = false;
        forceFlightSyncRequested = false;
        state.data_sync_in_progress = true;
        state.sync_stage = SyncStage::Starting;
        state.sync_completed = 0;
        state.sync_total = 0;

        Serial.println(activeFullSync
            ? "Spawning background full data refresh..."
            : (activeFlightSync ? "Spawning background flight refresh..." : "Spawning background data update task..."));
        BaseType_t result = xTaskCreate(
            backgroundSyncTaskTrampoline,
            "BgUpdateTask",
            8192,
            this,
            1,
            &backgroundSyncTaskHandle
        );
        if (result != pdPASS) {
            Serial.println("DataSyncService: Failed to create background update task.");
            state.data_sync_in_progress = false;
            isBackgroundSyncRunning = false;
            backgroundSyncTaskHandle = NULL;
            if (activeFullSync) forceFullSyncRequested = true;
            if (activeFlightSync) forceFlightSyncRequested = true;
            activeFullSync = false;
            activeFlightSync = false;
            lastFailedAttempt = millis();
        }
    }

}

void DataSyncService::backgroundSyncTaskTrampoline(void* parameter) {
    static_cast<DataSyncService*>(parameter)->runBackgroundSyncBody();
}

void DataSyncService::runBackgroundSyncBody() {
    Serial.println("Background Task: Starting API updates...");

    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("Background Task: WiFi offline. Will retry shortly.");
        lastFailedAttempt = millis();
        if (activeFullSync) forceFullSyncRequested = true;
        if (activeFlightSync) forceFlightSyncRequested = true;
        if (activeState) activeState->data_sync_in_progress = false;
        isBackgroundSyncRunning = false;
        backgroundSyncTaskHandle = NULL;
        activeFullSync = false;
        activeFlightSync = false;
        vTaskDelete(NULL);
        return;
    }

    AppState& state = *activeState;
    Config& config = state.config;
    bool nightModeLatched = activeNightModeLatched;
    const bool fullSync = activeFullSync;
    const bool flightOnlySync = activeFlightSync;
    const bool fetchLocation = fullSync && config.auto_detect;
    const bool syncTime = fullSync || isTimeRetryDue();

    if (fetchLocation) {
        setSyncStage(state, SyncStage::Location);
        if (timeService.fetchLocationData(config)) {
            Serial.println("Background Task: Location updated via IP.");
        }
        completeSyncStage(state);
    }

    if (syncTime) {
        setSyncStage(state, SyncStage::Time);
        markTimeSyncResult(timeService.syncNTP(config.timezone));
        completeSyncStage(state);
    }

    const bool timeSynced = TimeService::isTimeSynced();
    struct tm timeinfo = {};
    if (timeSynced) {
        time_t now = time(nullptr);
        localtime_r(&now, &timeinfo);
    }
    const int currentYear = timeSynced ? timeinfo.tm_year + 1900 : -1;
    const int currentYday = timeSynced ? timeinfo.tm_yday : -1;

    const bool fetchCalendar = !flightOnlySync && timeSynced && config.show_calendar &&
        config.calendar_show_holidays &&
        (fullSync || state.calendar.last_fetch_year != currentYear);
    const bool fetchDaylight = !flightOnlySync && timeSynced && config.show_daylight &&
        (fullSync || state.daylight.last_fetch_yday != currentYday);
    const bool fetchMoon = !flightOnlySync && timeSynced && config.show_moon &&
        (fullSync || state.moon.last_fetch_yday != currentYday);
    const bool fetchPopulation = !flightOnlySync && timeSynced && config.show_population &&
        (fullSync || state.population.last_fetch_yday != currentYday);
    const bool fetchWeather = !flightOnlySync &&
        (fullSync || isDue(SCREEN_WEATHER, config, nightModeLatched));
    const bool fetchAqi = !flightOnlySync &&
        (fullSync || isDue(SCREEN_AIR_QUALITY, config, nightModeLatched));
    const bool fetchIss = !flightOnlySync &&
        (fullSync || isDue(SCREEN_ISS, config, nightModeLatched));
    const bool fetchFlights = fullSync || flightOnlySync || isDue(SCREEN_FLIGHT, config, nightModeLatched);
    const bool fetchStocks = !flightOnlySync &&
        (fullSync || isDue(SCREEN_STOCK, config, nightModeLatched));
    const bool fetchCrypto = !flightOnlySync &&
        (fullSync || isDue(SCREEN_CRYPTO, config, nightModeLatched));
    const bool fetchCurrency = !flightOnlySync &&
        (fullSync || isDue(SCREEN_CURRENCY, config, nightModeLatched));

    uint8_t total = fetchLocation + syncTime + fetchCalendar + fetchDaylight + fetchMoon +
        fetchPopulation + fetchWeather + fetchAqi + fetchIss + fetchFlights +
        fetchStocks + fetchCrypto + fetchCurrency;
    state.sync_total = total > 0 ? total : 1;
    if (fetchCalendar || fetchDaylight || fetchMoon || fetchPopulation) {
        lastTimeDependentAttempt = millis();
    }

    if (fetchCalendar) {
        setSyncStage(state, SyncStage::Calendar);
        calendarService.fetchHolidays(config.country_code, state.calendar);
        completeSyncStage(state);
    }
    if (fetchDaylight) {
        setSyncStage(state, SyncStage::Daylight);
        daylightService.fetchDaylight(config, state.daylight);
        completeSyncStage(state);
    }
    if (fetchMoon) {
        setSyncStage(state, SyncStage::Moon);
        moonService.fetchMoon(config, state.moon);
        completeSyncStage(state);
    }
    if (fetchPopulation) {
        setSyncStage(state, SyncStage::Population);
        populationService.fetchPopulation(config, state.population);
        completeSyncStage(state);
    }

    if (fetchWeather) {
        setSyncStage(state, SyncStage::Weather);
        bool weatherFetched = weatherService.fetchWeather(config, state.weather, TimeService::getCurrentTime(config.time_format));
        markWeatherFetchResult(weatherFetched);
        completeSyncStage(state);
    }
    if (fetchAqi) {
        setSyncStage(state, SyncStage::AirQuality);
        airQualityService.fetchAirQuality(config, state.aqi);
        markFetched(SCREEN_AIR_QUALITY);
        completeSyncStage(state);
    }
    if (fetchIss) {
        setSyncStage(state, SyncStage::Iss);
        issService.fetchIss(config, state.iss, fullSync);
        markFetched(SCREEN_ISS);
        completeSyncStage(state);
    }
    if (fetchFlights) {
        setSyncStage(state, SyncStage::Flights);
        flightService.fetchFlights(config, state.flight);
        markFetched(SCREEN_FLIGHT);
        completeSyncStage(state);
    }
    if (fetchStocks) {
        setSyncStage(state, SyncStage::Stocks);
        for (int i = 0; i < config.stock_count; i++) stockService.fetchStock(config.stock_symbols[i], state.stocks[i]);
        markFetched(SCREEN_STOCK);
        completeSyncStage(state);
    }
    if (fetchCrypto) {
        setSyncStage(state, SyncStage::Crypto);
        for (int i = 0; i < config.crypto_count; i++) cryptoService.fetchPrice(config.crypto_ids[i], state.cryptos[i]);
        markFetched(SCREEN_CRYPTO);
        completeSyncStage(state);
    }
    if (fetchCurrency) {
        setSyncStage(state, SyncStage::Currency);
        for (int i = 0; i < config.currency_count; i++) currencyService.fetchRate(config.currency_bases[i], config.currency_targets[i], state.currencies[i]);
        markFetched(SCREEN_CURRENCY);
        completeSyncStage(state);
    }

    if (fullSync || (!flightOnlySync && isGlobalSyncDue(config, nightModeLatched))) markGlobalSynced();
    if (fullSync) configManager.saveConfig(config);
    lastFailedAttempt = 0;

    Serial.println("Background Task: Updates complete.");
    state.sync_stage = SyncStage::Ready;
    state.data_sync_in_progress = false;
    isBackgroundSyncRunning = false;
    backgroundSyncTaskHandle = NULL;
    activeFullSync = false;
    activeFlightSync = false;
    vTaskDelete(NULL);
}

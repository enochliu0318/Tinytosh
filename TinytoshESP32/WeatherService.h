#ifndef WEATHER_SERVICE_H
#define WEATHER_SERVICE_H

#include <Arduino.h>

#include "structs.h"

class WeatherService {
public:
    WeatherService();
    
    bool fetchWeather(const Config& config, WeatherData& data, const String& updateTime);
    static String getWeatherIcon(int wmo_code);
    static String getWeatherDescription(int wmo_code);
    static bool isWeatherValid(const WeatherData& data);

private:
    static constexpr const char* WEATHER_API_BASE = "https://api.open-meteo.com/v1/forecast";
    static constexpr const char* WEATHER_FALLBACK_API_BASE = "https://api.met.no/weatherapi/locationforecast/2.0/compact";
    static constexpr int WEATHER_TLS_HANDSHAKE_TIMEOUT_SEC = 5;

    static bool weatherValueSelected(const Config& config, const char* key);
    bool fetchOpenMeteo(const Config& config, WeatherData& data, const String& updateTime);
    bool fetchMetNo(const Config& config, WeatherData& data, const String& updateTime);
};

#endif
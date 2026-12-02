#include "WeatherService.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

namespace {
int metNoSymbolToWmoCode(String symbol, float cloudCover) {
    symbol.toLowerCase();
    if (symbol.indexOf("thunder") >= 0) return 95;
    if (symbol.indexOf("snow") >= 0 || symbol.indexOf("sleet") >= 0) return 71;
    if (symbol.indexOf("rain") >= 0 || symbol.indexOf("shower") >= 0) return 61;
    if (symbol.indexOf("fog") >= 0) return 45;
    if (symbol.indexOf("clearsky") >= 0) return 0;
    if (symbol.indexOf("fair") >= 0) return 1;
    if (symbol.indexOf("partlycloudy") >= 0) return 2;
    if (symbol.indexOf("cloudy") >= 0) return 3;
    if (isnan(cloudCover)) return -1;
    if (cloudCover < 12.5f) return 0;
    if (cloudCover < 37.5f) return 1;
    if (cloudCover < 75.0f) return 2;
    return 3;
}
}

WeatherService::WeatherService() {}

String WeatherService::getWeatherDescription(int wmo_code) {
    if (wmo_code == 0) return "Clear Sky";
    if (wmo_code >= 1 && wmo_code <= 3) return "Cloudy";
    if (wmo_code >= 45 && wmo_code <= 48) return "Fog";
    if (wmo_code >= 51 && wmo_code <= 67) return "Rain";
    if (wmo_code >= 71 && wmo_code <= 77) return "Snow";
    if (wmo_code >= 95) return "Thunder";
    return "Unknown";
}

String WeatherService::getWeatherIcon(int wmo_code) {
  if (wmo_code == 0) return "☀️"; 
  if (wmo_code == 1 || wmo_code == 2 || wmo_code == 3) return "🌤️"; 
  if (wmo_code <= 48) return "🌫️"; 
  if (wmo_code <= 55) return "🌧️"; 
  if (wmo_code <= 65) return "☔"; 
  if (wmo_code <= 75) return "❄️"; 
  if (wmo_code <= 86) return "🌨️"; 
  if (wmo_code <= 99) return "🌩️"; 
  return "❓";
}

bool WeatherService::isWeatherValid(const WeatherData& data) {
    return !isnan(data.temp) && data.weather_code != -1;
}

bool WeatherService::weatherValueSelected(const Config& config, const char* key) {
    for (int i = 0; i < 6; i++) {
        if (config.weather_values[i] == key) return true;
    }
    return false;
}

bool WeatherService::fetchWeather(const Config& config, WeatherData& data, const String& updateTime) {
  data.error = "";
  if (fetchOpenMeteo(config, data, updateTime)) return true;

  Serial.println("WeatherService: Open-Meteo unavailable; trying MET Norway fallback.");
  if (fetchMetNo(config, data, updateTime)) return true;

  data.error = "Weather providers are unavailable; retrying automatically";
  Serial.println("WeatherService: All weather providers failed.");
  return false;
}

bool WeatherService::fetchOpenMeteo(const Config& config, WeatherData& data, const String& updateTime) {
  String current = "temperature_2m,weather_code,is_day";
  bool wantFeels = weatherValueSelected(config, "feels");
  bool wantHumidity = weatherValueSelected(config, "humidity");
  bool wantWind = weatherValueSelected(config, "wind");
  bool wantPrecipitation = weatherValueSelected(config, "precipitation");
  bool wantPressure = weatherValueSelected(config, "pressure");
  bool wantVisibility = weatherValueSelected(config, "visibility");
  if (wantFeels) current += ",apparent_temperature";
  if (wantHumidity) current += ",relative_humidity_2m";
  if (wantWind) current += ",wind_speed_10m";
  if (wantPrecipitation) current += ",precipitation_probability";
  if (wantPressure) current += ",surface_pressure";
  if (wantVisibility) current += ",visibility";

  String url = String(WEATHER_API_BASE) + "?latitude=" + String(config.latitude, 4) +
                "&longitude=" + String(config.longitude, 4) +
                "&current=" + current;

  Serial.println("WeatherService: Fetching weather data from Open-Meteo -> " + url);

  HTTPClient http;
  WiFiClientSecure client;
  client.setInsecure();
  client.setHandshakeTimeout(WEATHER_TLS_HANDSHAKE_TIMEOUT_SEC);

  http.setReuse(false);
  if (!http.begin(client, url)) {
    Serial.println("WeatherService: Failed to initialize HTTPS request.");
    http.end();
    return false;
  }
  http.setConnectTimeout(5000);
  http.setTimeout(5000);
  int httpCode = http.GET();

  if (httpCode == HTTP_CODE_OK) {
    String payload = http.getString();
    DynamicJsonDocument doc(4096);
    DeserializationError error = deserializeJson(doc, payload);

    if (!error && !doc["current"]["temperature_2m"].isNull() &&
        !doc["current"]["weather_code"].isNull()) {
      JsonObject cur = doc["current"];
      float temp_c = cur["temperature_2m"].as<float>();
      WeatherData fresh = data;
      fresh.temp = (config.temp_unit == "F") ? temp_c * 1.8 + 32 : temp_c;

      if (wantFeels) {
          float apparent_temp_c = cur["apparent_temperature"].as<float>();
          fresh.apparent_temperature = (config.temp_unit == "F") ? apparent_temp_c * 1.8 + 32 : apparent_temp_c;
      } else {
          fresh.apparent_temperature = NAN;
      }
      fresh.humidity = wantHumidity ? cur["relative_humidity_2m"].as<int>() : 0;
      fresh.wind_speed = wantWind ? cur["wind_speed_10m"].as<float>() : NAN;
      fresh.precipitation_probability = wantPrecipitation ? cur["precipitation_probability"].as<float>() : NAN;
      fresh.pressure = wantPressure ? cur["surface_pressure"].as<float>() : NAN;
      fresh.visibility = wantVisibility ? cur["visibility"].as<float>() : NAN;

      fresh.weather_code = cur["weather_code"].as<int>();
      fresh.is_day = cur["is_day"].as<bool>();
      fresh.update_time = updateTime;
      fresh.source = "Open-Meteo";
      fresh.error = "";
      data = fresh;

      Serial.printf("WeatherService: Success! Temp: %.1f%s, Code: %d\n", data.temp, config.temp_unit.c_str(), data.weather_code);

      http.end();
      return true;

    } else {
      Serial.printf("WeatherService: Open-Meteo response was invalid: %s\n", error ? error.c_str() : "missing current values");
      http.end();
      return false;
    }
  } else {
    Serial.printf("WeatherService: Open-Meteo HTTP GET failed, code: %d\n", httpCode);
    http.end();
    return false;
  }
}

bool WeatherService::fetchMetNo(const Config& config, WeatherData& data, const String& updateTime) {
  String url = String(WEATHER_FALLBACK_API_BASE) + "?lat=" + String(config.latitude, 4) +
               "&lon=" + String(config.longitude, 4);
  Serial.println("WeatherService: Fetching fallback weather from MET Norway -> " + url);

  HTTPClient http;
  WiFiClientSecure client;
  client.setInsecure();
  client.setHandshakeTimeout(WEATHER_TLS_HANDSHAKE_TIMEOUT_SEC);

  http.setReuse(false);
  if (!http.begin(client, url)) {
    Serial.println("WeatherService: Failed to initialize MET Norway request.");
    http.end();
    return false;
  }
  http.setUserAgent("Tinytosh/1.0 (https://github.com/VladimirGitsarev/Tinytosh)");
  http.setConnectTimeout(5000);
  http.setTimeout(5000);

  int httpCode = http.GET();
  if (httpCode != HTTP_CODE_OK) {
    Serial.printf("WeatherService: MET Norway HTTP GET failed, code: %d\n", httpCode);
    http.end();
    return false;
  }

  DynamicJsonDocument filter(768);
  JsonObject properties = filter.createNestedObject("properties");
  JsonArray timeSeries = properties.createNestedArray("timeseries");
  JsonObject firstSeries = timeSeries.createNestedObject();
  JsonObject dataFilter = firstSeries.createNestedObject("data");
  JsonObject instantFilter = dataFilter.createNestedObject("instant");
  JsonObject detailsFilter = instantFilter.createNestedObject("details");
  detailsFilter["air_temperature"] = true;
  detailsFilter["relative_humidity"] = true;
  detailsFilter["wind_speed"] = true;
  detailsFilter["cloud_area_fraction"] = true;
  JsonObject nextHourFilter = dataFilter.createNestedObject("next_1_hours");
  nextHourFilter.createNestedObject("summary")["symbol_code"] = true;
  JsonObject nextSixHoursFilter = dataFilter.createNestedObject("next_6_hours");
  nextSixHoursFilter.createNestedObject("summary")["symbol_code"] = true;
  JsonObject nextTwelveHoursFilter = dataFilter.createNestedObject("next_12_hours");
  nextTwelveHoursFilter.createNestedObject("summary")["symbol_code"] = true;

  DynamicJsonDocument doc(32768);
  DeserializationError error = deserializeJson(
      doc, http.getStream(), DeserializationOption::Filter(filter));
  http.end();
  if (error) {
    Serial.printf("WeatherService: MET Norway JSON parsing failed: %s\n", error.c_str());
    return false;
  }

  JsonArray series = doc["properties"]["timeseries"].as<JsonArray>();
  if (series.isNull() || series.size() == 0) {
    Serial.println("WeatherService: MET Norway response contained no forecast.");
    return false;
  }

  JsonObject instant = series[0]["data"]["instant"]["details"];
  if (instant["air_temperature"].isNull()) {
    Serial.println("WeatherService: MET Norway response contained no temperature.");
    return false;
  }

  String symbol = series[0]["data"]["next_1_hours"]["summary"]["symbol_code"] | "";
  if (symbol.isEmpty()) symbol = series[0]["data"]["next_6_hours"]["summary"]["symbol_code"] | "";
  if (symbol.isEmpty()) symbol = series[0]["data"]["next_12_hours"]["summary"]["symbol_code"] | "";

  const bool wantHumidity = weatherValueSelected(config, "humidity");
  const bool wantWind = weatherValueSelected(config, "wind");
  const float tempC = instant["air_temperature"].as<float>();
  const float cloudCover = instant["cloud_area_fraction"] | NAN;
  const int weatherCode = metNoSymbolToWmoCode(symbol, cloudCover);
  if (weatherCode < 0) {
    Serial.println("WeatherService: MET Norway response contained no usable weather condition.");
    return false;
  }

  WeatherData fresh = data;
  fresh.temp = (config.temp_unit == "F") ? tempC * 1.8f + 32.0f : tempC;
  fresh.apparent_temperature = NAN;
  fresh.humidity = wantHumidity ? instant["relative_humidity"].as<int>() : 0;
  fresh.wind_speed = wantWind && !instant["wind_speed"].isNull()
      ? instant["wind_speed"].as<float>() * 3.6f
      : NAN;
  fresh.precipitation_probability = NAN;
  fresh.pressure = NAN;
  fresh.visibility = NAN;
  fresh.weather_code = weatherCode;
  fresh.is_day = symbol.indexOf("_day") >= 0;
  fresh.update_time = updateTime;
  fresh.source = "MET Norway";
  fresh.error = "";
  data = fresh;

  Serial.printf("WeatherService: MET Norway fallback succeeded. Temp: %.1f%s, Code: %d\n",
                data.temp, config.temp_unit.c_str(), data.weather_code);
  return true;
}
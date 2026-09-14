#include "WeatherManager.h"
#include "loc.h"
#include <windows.h>
#include <wininet.h>
#include <string>
#include <thread>
#include <sstream>
#include <iomanip>
#include <cmath>
#include <algorithm>
#include <cctype>
#include <cwctype>

#pragma comment(lib, "wininet.lib")

static std::wstring Utf8ToWide(const std::string& str)
{
    if (str.empty()) return L"";
    int size = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, nullptr, 0);
    if (size <= 1) return L"";
    std::wstring wstr(size - 1, 0);
    MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, &wstr[0], size);
    return wstr;
}

static std::string WideToUtf8(const std::wstring& wstr)
{
    if (wstr.empty()) return "";
    int size = WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return "";
    std::string str(size - 1, 0);
    WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, &str[0], size, nullptr, nullptr);
    return str;
}

static std::string UrlEncode(const std::string& value)
{
    std::ostringstream escaped;
    escaped.fill('0');
    escaped << std::hex;
    for (unsigned char c : value)
    {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
        {
            escaped << c;
        }
        else if (c == ' ')
        {
            escaped << "%20";
        }
        else
        {
            escaped << '%' << std::uppercase << std::setw(2) << (int)c;
        }
    }
    return escaped.str();
}

static std::string HttpGet(const std::string& url)
{
    std::string result;
    HINTERNET hInternet = InternetOpenA("LetItRainFX/1.0", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    if (!hInternet) return result;

    DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE;
    if (url.find("https://") == 0)
    {
        flags |= INTERNET_FLAG_SECURE;
    }

    HINTERNET hUrl = InternetOpenUrlA(hInternet, url.c_str(), NULL, 0, flags, 0);
    if (hUrl)
    {
        char buffer[4096];
        DWORD bytesRead = 0;
        while (InternetReadFile(hUrl, buffer, sizeof(buffer) - 1, &bytesRead) && bytesRead > 0)
        {
            buffer[bytesRead] = '\0';
            result += buffer;
        }
        InternetCloseHandle(hUrl);
    }
    InternetCloseHandle(hInternet);
    return result;
}

static std::string ExtractJsonString(const std::string& json, const std::string& key)
{
    std::string needle = "\"" + key + "\":\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return "";
    pos += needle.length();
    size_t end = json.find("\"", pos);
    if (end == std::string::npos) return "";
    return json.substr(pos, end - pos);
}

static bool ExtractJsonDouble(const std::string& json, const std::string& key, double& val)
{
    std::string needle = "\"" + key + "\":";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return false;
    pos += needle.length();
    try
    {
        val = std::stod(json.substr(pos));
        return true;
    }
    catch (...)
    {
        return false;
    }
}

static bool ExtractJsonInt(const std::string& json, const std::string& key, int& val)
{
    std::string needle = "\"" + key + "\":";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return false;
    pos += needle.length();
    try
    {
        val = std::stoi(json.substr(pos));
        return true;
    }
    catch (...)
    {
        return false;
    }
}

static std::string ExtractJsonSubObject(const std::string& json, const std::string& key)
{
    const std::string needle = "\"" + key + "\":{";
    const size_t start = json.find(needle);
    if (start == std::string::npos) return "";

    size_t i = start + needle.length() - 1;
    int depth = 0;
    for (; i < json.size(); ++i)
    {
        if (json[i] == '{') depth++;
        else if (json[i] == '}')
        {
            depth--;
            if (depth == 0)
            {
                return json.substr(start + needle.length() - 1, i - (start + needle.length() - 1) + 1);
            }
        }
    }
    return "";
}

static std::wstring TrimWhitespace(std::wstring value)
{
    while (!value.empty() && iswspace(value.front())) value.erase(value.begin());
    while (!value.empty() && iswspace(value.back())) value.pop_back();
    return value;
}

static std::string FindPreferredGeocodingResult(const std::string& json, const std::string& requestedCountry)
{
    const size_t resultsStart = json.find("\"results\":[");
    if (resultsStart == std::string::npos) return "";

    std::string firstResult;
    std::string bestPopResult;
    int maxPopulation = -1;

    for (size_t pos = resultsStart; (pos = json.find('{', pos)) != std::string::npos; ++pos)
    {
        int depth = 0;
        size_t end = pos;
        for (; end < json.size(); ++end)
        {
            if (json[end] == '{') ++depth;
            else if (json[end] == '}' && --depth == 0) break;
        }
        if (end == json.size()) break;

        const std::string result = json.substr(pos, end - pos + 1);
        if (firstResult.empty()) firstResult = result;

        // Track result with highest population for generic city queries
        int population = 0;
        ExtractJsonInt(result, "population", population);
        if (population > maxPopulation)
        {
            maxPopulation = population;
            bestPopResult = result;
        }

        // If user specified a country/country-code in query, check for matching country
        if (!requestedCountry.empty())
        {
            std::string countryCode = ExtractJsonString(result, "country_code");
            std::string country = ExtractJsonString(result, "country");

            std::transform(countryCode.begin(), countryCode.end(), countryCode.begin(),
                [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            std::transform(country.begin(), country.end(), country.begin(),
                [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

            if (countryCode == requestedCountry || country.find(requestedCountry) != std::string::npos)
            {
                return result;
            }
        }

        pos = end;
    }

    // Return highest population result if available, otherwise default to first API result
    if (!bestPopResult.empty())
    {
        return bestPopResult;
    }
    return firstResult;
}

WeatherReport WeatherManager::FetchWeatherSync(const std::wstring& locationQuery)
{
    WeatherReport report;
    double lat = 0.0, lon = 0.0;
    std::wstring locName;

    // Check if user entered manual coordinates directly e.g. "44.89, 12.48"
    bool isCoords = false;
    size_t comma = locationQuery.find(L',');
    if (comma != std::wstring::npos)
    {
        try
        {
            lat = std::stod(locationQuery.substr(0, comma));
            lon = std::stod(locationQuery.substr(comma + 1));
            locName = locationQuery;
            isCoords = true;
        }
        catch (...)
        {
            isCoords = false;
        }
    }

    if (!isCoords)
    {
        // Trim whitespace
        std::wstring trimmed = TrimWhitespace(locationQuery);

        if (trimmed.empty() || trimmed == L"auto")
        {
            // IP Geolocation
            std::string ipJson = HttpGet("http://ip-api.com/json/");
            if (!ExtractJsonDouble(ipJson, "lat", lat) || !ExtractJsonDouble(ipJson, "lon", lon))
            {
                report.success = false;
                report.statusText = T(IDS_WEATHER_IP_FAILED);
                return report;
            }
            std::string city = ExtractJsonString(ipJson, "city");
            std::string country = ExtractJsonString(ipJson, "country");
            locName = Utf8ToWide(city);
            if (!country.empty())
            {
                locName += L", " + Utf8ToWide(country);
            }
        }
        else
        {
            // Geocoding city search via Open-Meteo
            std::wstring city = trimmed;
            std::wstring requestedCountry;
            size_t separator = trimmed.find(L',');
            if (separator != std::wstring::npos)
            {
                city = TrimWhitespace(trimmed.substr(0, separator));
                requestedCountry = TrimWhitespace(trimmed.substr(separator + 1));
            }

            std::string queryUtf8 = WideToUtf8(city);
            std::string countryUtf8 = WideToUtf8(requestedCountry);
            std::transform(countryUtf8.begin(), countryUtf8.end(), countryUtf8.begin(),
                [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            std::string geoUrl = "https://geocoding-api.open-meteo.com/v1/search?name=" + UrlEncode(queryUtf8) + "&count=10&format=json";
            std::string geoJson = HttpGet(geoUrl);
            std::string result = FindPreferredGeocodingResult(geoJson, countryUtf8);

            if (result.empty() || !ExtractJsonDouble(result, "latitude", lat) ||
                !ExtractJsonDouble(result, "longitude", lon))
            {
                report.success = false;
                report.statusText = std::wstring(T(IDS_WEATHER_NOT_FOUND)) + L" " + trimmed;
                return report;
            }
            std::string name = ExtractJsonString(result, "name");
            std::string country = ExtractJsonString(result, "country");
            locName = Utf8ToWide(name);
            if (!country.empty())
            {
                locName += L", " + Utf8ToWide(country);
            }
        }
    }

    report.locationName = locName;
    report.latitude = lat;
    report.longitude = lon;

    // Query Open-Meteo forecast API
    char weatherUrl[384];
    snprintf(weatherUrl, sizeof(weatherUrl),
        "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f&current=temperature_2m,precipitation,weather_code",
        lat, lon);

    std::string weatherJson = HttpGet(weatherUrl);
    if (weatherJson.empty())
    {
        report.success = false;
        report.statusText = T(IDS_WEATHER_SERVICE_ERROR);
        return report;
    }

    const std::string currentJson = ExtractJsonSubObject(weatherJson, "current");
    const std::string& weatherData = currentJson.empty() ? weatherJson : currentJson;

    ExtractJsonDouble(weatherData, "temperature_2m", report.temperature);
    ExtractJsonDouble(weatherData, "precipitation", report.precipitation);

    int code = -1;
    if (!ExtractJsonInt(weatherData, "weather_code", code))
    {
        ExtractJsonInt(weatherData, "weathercode", code);
    }
    report.weatherCode = code;

    // Interpret condition
    // Snow: 71, 73, 75, 77, 85, 86
    if (code == 71 || code == 73 || code == 75 || code == 77 || code == 85 || code == 86)
    {
        report.status = WeatherStatus::SNOW;
    }
    // Rain: 51..67, 80..82, 95..99, or precipitation > 0.05
    else if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82) || (code >= 95 && code <= 99) || report.precipitation > 0.05)
    {
        report.status = WeatherStatus::RAIN;
    }
    else
    {
        report.status = WeatherStatus::CLEAR;
    }

    report.success = true;

    const WCHAR* conditionDesc = T(IDS_WEATHER_CLEAR);
    if (report.status == WeatherStatus::RAIN)
    {
        conditionDesc = T(IDS_WEATHER_RAIN_ACTIVE);
    }
    else if (report.status == WeatherStatus::SNOW)
    {
        conditionDesc = T(IDS_WEATHER_SNOW_ACTIVE);
    }

    double tempF = (report.temperature * 9.0 / 5.0) + 32.0;
    wchar_t tempBuf[64];
    swprintf_s(tempBuf, L"%.1f\u00B0C / %.1f\u00B0F", report.temperature, tempF);

    report.statusText = report.locationName + L" (" + tempBuf + L") - " + conditionDesc;
    return report;
}

void WeatherManager::FetchWeatherAsync(const std::wstring& locationQuery, std::function<void(const WeatherReport& report)> callback)
{
    std::thread([locationQuery, callback]()
    {
        WeatherReport report = FetchWeatherSync(locationQuery);
        if (callback)
        {
            callback(report);
        }
    }).detach();
}
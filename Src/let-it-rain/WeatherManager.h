#pragma once

#include <string>
#include <functional>

enum class WeatherStatus
{
	UNKNOWN,
	RAIN,
	SNOW,
	CLEAR
};

struct WeatherReport
{
	bool success = false;
	std::wstring locationName;
	double latitude = 0.0;
	double longitude = 0.0;
	double temperature = 0.0;
	double precipitation = 0.0;
	int weatherCode = -1;
	WeatherStatus status = WeatherStatus::UNKNOWN;
	std::wstring statusText;
};

class WeatherManager
{
public:
	// Fetches weather synchronously for given location query (empty = auto IP)
	static WeatherReport FetchWeatherSync(const std::wstring& locationQuery);

	// Fetches weather asynchronously on background thread and calls callback on completion
	static void FetchWeatherAsync(const std::wstring& locationQuery, std::function<void(const WeatherReport& report)> callback);
};

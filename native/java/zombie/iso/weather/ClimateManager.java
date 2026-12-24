package zombie.iso.weather;

import pzre.bridge.NativeClimate;
import pzre.bridge.NativeClimate.Field;

public final class ClimateManager {
    private static final ClimateManager instance = new ClimateManager();

    public static ClimateManager getInstance() { return instance; }
    public float getTemperature() { return NativeClimate.get(Field.TEMPERATURE); }
    public float getHumidity() { return NativeClimate.get(Field.HUMIDITY); }
    public float getWindIntensity() { return NativeClimate.get(Field.WIND); }
    public float getWindAngleDegrees() { return NativeClimate.get(Field.WIND_DEGREES); }
    public float getWindAngleRadians() { return (float) Math.toRadians(getWindAngleDegrees()); }
    public float getFogIntensity() { return NativeClimate.get(Field.FOG); }
    public float getPrecipitationIntensity() { return NativeClimate.get(Field.PRECIPITATION); }
    public float getCloudIntensity() { return NativeClimate.get(Field.CLOUD); }
    public float getDayLightStrength() { return NativeClimate.get(Field.DAYLIGHT); }
    public float getNightStrength() { return NativeClimate.get(Field.NIGHT); }
    public float getAmbient() { return NativeClimate.get(Field.AMBIENT); }
    public boolean isRaining() { return NativeClimate.getPrecipitation() == 1; }
    public boolean isSnowing() { return NativeClimate.getPrecipitation() == 2; }

    public static class AirFront {
        public AirFront() { }
    
        public float getStrength() { return 0; }
}

    public static class ClimateBool {
        public ClimateBool() { }
    
        public void setAdminValue(boolean p0) {  }
        public void setEnableAdmin(boolean p0) {  }
}

    public static class ClimateFloat {
        public ClimateFloat() { }
    
        public float getInternalValue() { return 0; }
        public void setAdminValue(float p0) {  }
        public void setEnableAdmin(boolean p0) {  }
}

    private final ClimateBool defaultBool = new ClimateBool();
    private final ClimateFloat defaultFloat = new ClimateFloat();
    private final ClimateColorInfo defaultLight = new ClimateColorInfo();
    private final ClimateForecaster defaultForecaster = new ClimateForecaster();
    private final zombie.erosion.season.ErosionSeason defaultSeason = new zombie.erosion.season.ErosionSeason();
    private final WeatherPeriod defaultPeriod = new WeatherPeriod();

    public float getAirMass() { return 0; }
    public zombie.iso.weather.ClimateManager.ClimateBool getClimateBool(int p0) { return defaultBool; }
    public zombie.iso.weather.ClimateManager.ClimateFloat getClimateFloat(int p0) { return defaultFloat; }
    public zombie.iso.weather.ClimateForecaster getClimateForecaster() { return defaultForecaster; }
    public zombie.iso.weather.ClimateColorInfo getGlobalLight() { return defaultLight; }
    public float getGlobalLightIntensity() { return 1.0f; }
    public boolean getPrecipitationIsSnow() { return false; }
    public float getRainIntensity() { return 0; }
    public zombie.erosion.season.ErosionSeason getSeason() { return defaultSeason; }
    public float getSnowFracNow() { return 0; }
    public float getSnowIntensity() { return 0; }
    public float getSnowStrength() { return 0; }
    public zombie.iso.weather.WeatherPeriod getWeatherPeriod() { return defaultPeriod; }
}

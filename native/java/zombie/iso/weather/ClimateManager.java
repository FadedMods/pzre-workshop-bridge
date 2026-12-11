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
}

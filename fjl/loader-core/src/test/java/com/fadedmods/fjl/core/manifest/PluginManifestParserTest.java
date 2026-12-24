package com.fadedmods.fjl.core.manifest;

import com.fadedmods.fjl.api.PluginEnvironment;
import com.fadedmods.fjl.api.PluginManifest;
import org.junit.jupiter.api.Test;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;

class PluginManifestParserTest {

    private final PluginManifestParser parser = new PluginManifestParser();

    private static final String VALID = """
            {
              "schemaVersion": 1,
              "id": "faded.example.hello",
              "name": "Hello",
              "version": "1.0.0",
              "description": "test",
              "authors": ["Faded"],
              "environment": "BOTH",
              "minimumLoaderVersion": "0.1.0",
              "supportedPZBuilds": ["42.20.*"],
              "entrypoints": { "common": ["com.fadedmods.example.ExamplePlugin"], "client": [], "server": [] },
              "mixinConfigs": { "common": [], "client": [], "server": [] },
              "depends": { "fjl": ">=0.1.0" },
              "optionalDepends": {},
              "conflicts": [],
              "transforming": false,
              "required": true
            }
            """;

    @Test
    void parseValid() {
        PluginManifest m = parser.parseJson(VALID);
        assertEquals("faded.example.hello", m.getId());
        assertEquals(PluginEnvironment.BOTH, m.getEnvironment());
        assertFalse(m.isTransforming());
        assertTrue(m.isRequired());
        assertEquals(1, m.getEntrypoints("common").size());
    }

    @Test
    void rejectInvalidId() {
        String json = VALID.replace("faded.example.hello", "Invalid-ID");
        assertThrows(Exception.class, () -> parser.parseJson(json));
    }

    @Test
    void rejectMissingFields() {
        assertThrows(ManifestValidationException.class, () -> parser.parseJson("{\"schemaVersion\":1}"));
    }

    @Test
    void rejectBadJson() {
        assertThrows(ManifestValidationException.class, () -> parser.parseJson("{not json"));
    }

    @Test
    void rejectWrongSchema() {
        String json = VALID.replace("\"schemaVersion\": 1", "\"schemaVersion\": 99");
        assertThrows(ManifestValidationException.class, () -> parser.parseJson(json));
    }

    @Test
    void rejectInvalidSideShape() {
        String json = VALID.replace("\"client\": []", "\"client\": \"not-an-array\"");
        assertThrows(ManifestValidationException.class, () -> parser.parseJson(json));
    }

    @Test
    void rejectMixinConfigWhenNotTransforming() {
        String json = VALID.replace("\"mixinConfigs\": { \"common\": []",
                "\"mixinConfigs\": { \"common\": [\"example.mixins.json\"]");
        assertThrows(ManifestValidationException.class, () -> parser.parseJson(json));
    }

    @Test
    void rejectTransformingWithoutMixinConfig() {
        String json = VALID.replace("\"transforming\": false", "\"transforming\": true");
        assertThrows(ManifestValidationException.class, () -> parser.parseJson(json));
    }

    @Test
    void rejectWrongSideMixinConfig() {
        String json = VALID
                .replace("\"environment\": \"BOTH\"", "\"environment\": \"SERVER\"")
                .replace("\"mixinConfigs\": { \"common\": [], \"client\": [], \"server\": [] }",
                        "\"mixinConfigs\": { \"common\": [], \"client\": [\"client.mixins.json\"], \"server\": [] }")
                .replace("\"transforming\": false", "\"transforming\": true");
        assertThrows(ManifestValidationException.class, () -> parser.parseJson(json));
    }

    @Test
    void rejectInvalidDependencyConstraint() {
        String json = VALID.replace("\">=0.1.0\"", "\">=not-a-version\"");
        assertThrows(ManifestValidationException.class, () -> parser.parseJson(json));
    }
}

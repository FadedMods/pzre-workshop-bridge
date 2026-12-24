package com.fadedmods.fjl.installer;

import com.google.gson.JsonObject;
import com.google.gson.JsonParser;
import org.junit.jupiter.api.Test;

import java.io.ByteArrayOutputStream;
import java.io.PrintStream;
import java.nio.charset.StandardCharsets;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;

class FJLInstallerMainJsonTest {

    @Test
    void jsonProtocolWritesExactlyOneCompactLine() throws Exception {
        PrintStream originalOut = System.out;
        ByteArrayOutputStream captured = new ByteArrayOutputStream();
        try (PrintStream replacement = new PrintStream(captured, true, StandardCharsets.UTF_8)) {
            System.setOut(replacement);
            assertEquals(FJLInstallerMain.EXIT_USAGE,
                    FJLInstallerMain.run(new String[]{"not-a-command", "--json"}));
        } finally {
            System.setOut(originalOut);
        }

        String output = captured.toString(StandardCharsets.UTF_8).strip();
        assertEquals(1, output.lines().count(), output);
        assertFalse(output.contains("\n"), output);

        JsonObject payload = JsonParser.parseString(output).getAsJsonObject();
        assertFalse(payload.get("ok").getAsBoolean());
        assertEquals(FJLInstallerMain.EXIT_USAGE, payload.get("code").getAsInt());
        assertEquals("not-a-command", payload.get("command").getAsString());
    }
}

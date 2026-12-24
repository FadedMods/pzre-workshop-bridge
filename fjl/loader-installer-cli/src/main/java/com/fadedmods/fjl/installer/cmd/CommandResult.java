package com.fadedmods.fjl.installer.cmd;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

public final class CommandResult {

    public record FileAction(String action, String path, String note) {
    }

    private final int code;
    private final String command;
    private final String message;
    private final List<FileAction> files = new ArrayList<>();
    private final Map<String, Object> details = new LinkedHashMap<>();

    public CommandResult(int code, String command, String message) {
        this.code = code;
        this.command = command;
        this.message = message;
    }

    public static CommandResult ok(String command, String message) {
        return new CommandResult(0, command, message);
    }

    public static CommandResult fail(int code, String command, String message) {
        return new CommandResult(code, command, message);
    }

    public CommandResult file(String action, String path, String note) {
        files.add(new FileAction(action, path, note));
        return this;
    }

    public CommandResult detail(String key, Object value) {
        details.put(key, value);
        return this;
    }

    public int getCode() {
        return code;
    }

    public String getCommand() {
        return command;
    }

    public String getMessage() {
        return message;
    }

    public List<FileAction> getFiles() {
        return files;
    }

    public Map<String, Object> getDetails() {
        return details;
    }

    public Map<String, Object> toJsonMap() {
        Map<String, Object> m = new LinkedHashMap<>();
        m.put("ok", code == 0);
        m.put("code", code);
        m.put("command", command);
        m.put("message", message);
        m.put("files", files.stream().map(f -> {
            Map<String, Object> fm = new LinkedHashMap<>();
            fm.put("action", f.action());
            fm.put("path", f.path());
            if (f.note() != null) {
                fm.put("note", f.note());
            }
            return fm;
        }).toList());
        m.put("details", details);
        return m;
    }
}

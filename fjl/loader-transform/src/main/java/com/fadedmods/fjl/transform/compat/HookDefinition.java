package com.fadedmods.fjl.transform.compat;

public record HookDefinition(
        String id,
        String className,
        String methodName,
        String methodDescriptor,
        String fingerprint,
        boolean required,
        InsertMode insertMode,
        String note
) {
    public enum InsertMode {
        HEAD_LOG,
        HEAD_CALLBACK,
        RETURN_LUA_BRIDGE_CALLBACK,
        NONE
    }
}

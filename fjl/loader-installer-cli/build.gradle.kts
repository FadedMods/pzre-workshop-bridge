plugins {
    application
}

dependencies {
    implementation(project(":loader-api"))
    implementation(project(":loader-core"))
    implementation(project(":loader-transform"))
    implementation(project(":loader-mixin"))
    implementation("com.google.code.gson:gson:2.11.0")
    implementation("org.ow2.asm:asm:9.8")
    implementation("org.ow2.asm:asm-tree:9.8")
    implementation("org.ow2.asm:asm-commons:9.8")
}

application {
    mainClass.set("com.fadedmods.fjl.installer.FJLInstallerMain")
    applicationName = "fjl"
}

tasks.jar {
    dependsOn(
        project(":loader-api").tasks.jar,
        project(":loader-core").tasks.jar,
        project(":loader-transform").tasks.jar,
        project(":loader-mixin").tasks.jar
    )
    manifest {
        attributes("Main-Class" to "com.fadedmods.fjl.installer.FJLInstallerMain")
    }
    duplicatesStrategy = DuplicatesStrategy.EXCLUDE
    from({
        configurations.runtimeClasspath.get()
            .filter { it.name.endsWith(".jar") }
            .map { zipTree(it) }
    })
}

if (System.getProperty("os.name").startsWith("Windows", ignoreCase = true)) {
    val testWindowsLauncher = tasks.register<Exec>("testWindowsLauncher") {
        dependsOn(tasks.jar)
        workingDir(rootProject.projectDir)
        // fjl.ps1 short-circuits Java discovery when PZ_GAME_DIR is set, which skips the
        // stale-Steam-library path this script asserts on. Clear it so the task does not depend
        // on the developer's ambient environment.
        environment("PZ_GAME_DIR", "")
        commandLine(
            "powershell.exe",
            "-NoLogo",
            "-NoProfile",
            "-NonInteractive",
            "-ExecutionPolicy",
            "Bypass",
            "-File",
            rootProject.file("scripts/test-fjl-windows.ps1")
        )
    }
    tasks.named("check") {
        dependsOn(testWindowsLauncher)
    }
}

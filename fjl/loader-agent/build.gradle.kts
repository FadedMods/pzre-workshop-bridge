plugins {
    `java-library`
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

val zombieBuddyApiJar = tasks.register<Jar>("zombieBuddyApiJar") {
    dependsOn(project(":loader-core").tasks.named("jar"))
    archiveFileName.set("zombiebuddy-api.jar")
    destinationDirectory.set(layout.buildDirectory.dir("compat-api"))
    from({ zipTree(project(":loader-core").tasks.named<Jar>("jar").get().archiveFile.get().asFile) }) {
        include("me/zed_0xff/zombie_buddy/**")
        include("META-INF/THIRD-PARTY-NOTICES.txt")
    }
}

tasks.jar {
    dependsOn(zombieBuddyApiJar)
    dependsOn(
        project(":loader-api").tasks.jar,
        project(":loader-core").tasks.jar,
        project(":loader-transform").tasks.jar,
        project(":loader-mixin").tasks.jar
    )
    manifest {
        attributes(
            "Premain-Class" to "com.fadedmods.fjl.agent.FJLAgent",
            "Agent-Class" to "com.fadedmods.fjl.agent.FJLAgent",
            "Can-Redefine-Classes" to "true",
            "Can-Retransform-Classes" to "true",
            "Implementation-Title" to "FadedJavaLoader-Agent",
            "Implementation-Version" to project.version
        )
    }
    duplicatesStrategy = DuplicatesStrategy.EXCLUDE
    from({
        configurations.runtimeClasspath.get()
            .filter { it.name.endsWith(".jar") }
            .map { zipTree(it) }
    }) {
        // The upstream package must be invisible while yielding to a real ZombieBuddy agent.
        exclude("me/zed_0xff/zombie_buddy/**")
    }
    from(zombieBuddyApiJar.flatMap { it.archiveFile }) {
        into("META-INF/fjl")
    }
}

tasks.register<Copy>("copyAgentToRelease") {
    dependsOn(tasks.jar)
    from(tasks.jar)
    into(rootProject.layout.projectDirectory.dir("release"))
    rename { "FadedJavaLoader-Agent-${project.version}.jar" }
}

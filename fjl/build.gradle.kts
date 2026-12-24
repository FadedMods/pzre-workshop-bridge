plugins {
    java
}

allprojects {
    group = "com.fadedmods.fjl"
    version = providers.gradleProperty("fjl.version").getOrElse("0.2.2")

    repositories {
        mavenCentral()
        maven("https://maven.fabricmc.net/") {
            name = "FabricMC"
            content {
                includeGroup("net.fabricmc")
            }
        }
    }
}

subprojects {
    apply(plugin = "java")

    configure<JavaPluginExtension> {
        toolchain {
            languageVersion.set(JavaLanguageVersion.of(25))
        }
        withSourcesJar()
        withJavadocJar()
    }

    tasks.withType<JavaCompile>().configureEach {
        options.encoding = "UTF-8"
        options.release.set(25)
    }

    tasks.withType<Test>().configureEach {
        useJUnitPlatform()
        testLogging {
            events("passed", "skipped", "failed")
            exceptionFormat = org.gradle.api.tasks.testing.logging.TestExceptionFormat.FULL
        }
    }

    dependencies {
        "testImplementation"("org.junit.jupiter:junit-jupiter:5.11.4")
        "testRuntimeOnly"("org.junit.platform:junit-platform-launcher")
    }
}

tasks.register("printVersion") {
    doLast {
        println("Faded's Java Loader version ${project.version}")
    }
}


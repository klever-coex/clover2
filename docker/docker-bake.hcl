variable "BUILD_MODE" { }
variable "REGISTRY" { }

variable "SOURCE_DATE_EPOCH" {
  type    = number
  default = 1796247404
}

variable "CLOVER2_VERSION" { }
variable "CLOVER2_GIT_HASH" { }

variable "LOCAL_CACHE" {
  default = ""
}

variable "LABELS" {
  default = {
    "org.opencontainers.image.authors"  = "Lapin Matvey"
    "org.opencontainers.image.licenses" = "MIT"
    "org.opencontainers.image.source"   = "https://github.com/klever-coex/clover2"
    "org.opencontainers.image.version"  = CLOVER2_VERSION
    "org.opencontainers.image.revision" = CLOVER2_GIT_HASH
    "org.opencontainers.image.created" = formattimestamp("YYYY-MM-DD'T'hh:mm:ssZ", SOURCE_DATE_EPOCH)
  }
}

# Platforms for deploy
variable "PLATFORMS" {
  default = [
    "linux/amd64",
    "linux/arm64",
  ]
}

# Image tags generator
function "tagged" {
  params = [name]
  result = compact([
    "${REGISTRY}${name}:${substr(CLOVER2_GIT_HASH, 0, 7)}", # TODO: remove this
    equal("master", BUILD_MODE) ? "${REGISTRY}${name}:dev-${CLOVER2_GIT_HASH}" : null,
    equal("master", BUILD_MODE) ? "${REGISTRY}${name}:dev" : null,
    # For auto update docs image via flux
    equal("master", BUILD_MODE) ? "${REGISTRY}${name}:${formattimestamp("YY.MM.DD-hhmm", SOURCE_DATE_EPOCH)}" : null,

    # Only the newest stable line owns the global aliases.
    equal("release", BUILD_MODE) ? "${REGISTRY}${name}:stable" : null,
    equal("release", BUILD_MODE) ? "${REGISTRY}${name}:latest" : null,
    contains(["release", "maintenance"], BUILD_MODE) ? "${REGISTRY}${name}:${join(".", slice(split(".", CLOVER2_VERSION), 0, 2))}" : null,
    contains(["release", "maintenance", "pre-release"], BUILD_MODE) ? "${REGISTRY}${name}:${CLOVER2_VERSION}" : null,
    equal("pre-release", BUILD_MODE) ? "${REGISTRY}${name}:pre-release" : null,
  ])
}

target "base" {
  context = "."
  labels = LABELS

  args = {
    CLOVER2_VERSION = "${CLOVER2_VERSION}"
    CLOVER2_GIT_HASH = "${CLOVER2_GIT_HASH}"
  }

  cache-from = LOCAL_CACHE == "1" ? ["type=local,src=.cache/docker"] : []
  cache-to   = LOCAL_CACHE == "1" ? ["type=local,dest=.cache/docker,mode=max"] : []
}

#      ____           ___           __                         __
#     / __/__  ____  / _ \___ ___  / /__  __ ____ _  ___ ___  / /_
#    / _// _ \/ __/ / // / -_) _ \/ / _ \/ // /  ' \/ -_) _ \/ __/
#   /_/  \___/_/   /____/\__/ .__/_/\___/\_, /_/_/_/\__/_//_/\__/
#                          /_/          /___/

target "docs-html" {
  dockerfile = "docker/docs/Dockerfile"
  target = "builder"

  inherits = ["base"]
}

target "clover2-docs" {
  dockerfile = "docker/docs/Dockerfile"
  tags = tagged("clover2-docs")

  inherits = ["base"]
  platforms = PLATFORMS
  contexts = {
    docs-html = "target:docs-html"
  }
}

target "frontend-html" {
  dockerfile = "docker/frontend/Dockerfile"
  target = "builder"

  inherits = ["base"]
}

target "clover2-frontend" {
  dockerfile = "docker/frontend/Dockerfile"
  tags = tagged("clover2-frontend")

  inherits = ["base"]
  platforms = PLATFORMS
  contexts = {
    frontend-html = "target:frontend-html"
  }
}

#       ____  ____  _____
#      / __ \/ __ \/ ___/
#     / /_/ / / / /\__ \
#    / _, _/ /_/ /___/ /
#   /_/ |_|\____//____/

target "ros" {
  dockerfile = "docker/ros/Dockerfile"
  name = tgt
  tags = tagged(tgt)
  target = tgt

  inherits = ["base"]

  args = {
    ROS_DISTRO = "jazzy"
  }

  matrix = {
    tgt = [ "clover2-ros" ]
  }
}

# CI only
target "ros-test" {
  dockerfile = "docker/ros/Dockerfile"
  target = "test-results"
  output = ["type=local,dest=test-results"]

  cache-to = []

  inherits = ["base"]

  args = {
    ROS_DISTRO = "jazzy"
  }
}

#       ____ _  ____ __                                       __
#      / __ \ |/ / // /    _______  ______  ____  ____  _____/ /_
#     / /_/ /   / // /_   / ___/ / / / __ \/ __ \/ __ \/ ___/ __/
#    / ____/   /__  __/  (__  ) /_/ / /_/ / /_/ / /_/ / /  / /_
#   /_/   /_/|_| /_/    /____/\__,_/ .___/ .___/\____/_/   \__/
#                                 /_/   /_/

target "_clover2-px4" {
  dockerfile = "docker/px4/Dockerfile"

  args = {
    PX4_VERSION = "94cb201" # v1.16.1
  }

  inherits = ["base"]
}

target "clover2-px4-deps" {
  inherits = ["_clover2-px4"]
  target = "clover2-px4-deps"
  tags = tagged("clover2-px4-deps")
}

target "clover2-px4-dev" {
  inherits = ["_clover2-px4"]
  target = "clover2-px4-dev"
  tags = tagged("clover2-px4-dev")
}

target "clover2-px4-sitl" {
  inherits = ["_clover2-px4"]
  target = "clover2-px4-sitl"
  tags = tagged("clover2-px4-sitl")
}

target "lint" {
  dockerfile = "docker/lint/Dockerfile.${lint-name}"
  name = lint-name

  inherits = ["base"]

  matrix = {
    lint-name = [
      # "cpp-lint",
      "python-lint"
    ]
  }
}

#      ___       _ __   __  _____
#     / _ )__ __(_) /__/ / / ___/______  __ _____  ___
#    / _  / // / / / _  / / (_ / __/ _ \/ // / _ \(_-<
#   /____/\_,_/_/_/\_,_/  \___/_/  \___/\_,_/ .__/___/
#                                          /_/

group "all" {
  targets = ["web", "ros", "px4"]
}

group "px4" {
  targets = ["clover2-px4-deps", "clover2-px4-dev", "clover2-px4-sitl"]
}

group "web" {
  targets = ["clover2-docs", "clover2-frontend"]
}

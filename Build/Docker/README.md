# Dockerfiles for Supported Platforms

This folder contains Dockerfiles for building images that can be used
for building TeamTalk binaries. The generated Docker images will
contains the necesssary tools for building TeamTalk binaries.

Use `docker-compose` to build the Docker images, e.g.:

`docker-compose build ubuntu26`

Afterwards start a container using the image like this:

`docker-compose run --rm ubuntu26`

The TeamTalk5 repository is now available in the container's
`/TeamTalk5` folder.

WebRTC must be checked out in the container as described in "Check Out
WebRTC" in `Library/TeamTalkLib/README.md`. depot_tools is already
installed in the images and the containers share a Docker volume in
`/webrtc` which keeps the checkout between containers:

`cd /webrtc`
`fetch --nohooks webrtc`
`echo 'target_os = ["android"]' >> .gclient` (only for `android`)
`cd src`
`git checkout branch-heads/8154`
`gclient sync -D`
`git apply --ignore-whitespace /TeamTalk5/Library/TeamTalkLib/build/webrtc/0001-Add-teamtalk-static-lib.patch`

To build TeamTalk run the following commands:

`cd /TeamTalk5`
`source env.sh`
`make CMAKE_EXTRA="-DWEBRTC_PATH=/webrtc" -C Build ubuntu26`

To build TeamTalk without WebRTC use
`make CMAKE_EXTRA="-DFEATURE_WEBRTC=OFF" -C Build ubuntu26` instead.

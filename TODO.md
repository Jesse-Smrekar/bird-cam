I want this camera to be running and waiting for motion. If motion is detected, record for 30 seconds, save it locally to the SD card as a buffer in case of network issues, then asyncronously upload the recording to a remote server that we also need to make a plan/design for. 


SEEED CAMERA
I dont need any web interface for the camera, it's only interaction will be to upload to the remote server. You can remove anything that is not essential to accomplishing this.




REMOTE SERVER
I am running debian on a raspberry pi. The pi has a jellyfin server already and I would like the videos to appear there.
all of the current photos and videos live in /external_drive/photos on the pi.



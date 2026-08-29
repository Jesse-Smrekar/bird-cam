// secret configuration values
// copy this file as a template to a file called "conf.h" and populate the secrets
// tuning constants that are not secret live in config.h

#define WIFI_SSID     "XXXXXXXXXX"
#define WIFI_PASS     "XXXXXXXXXX"

// Raspberry Pi running the ingest service (see server/).
#define SERVER_HOST   "192.168.1.10"
#define SERVER_PORT   8080
#define UPLOAD_TOKEN  "XXXXXXXXXX"   // must match auth_token in the server config

// Identifies this camera in server logs and filenames.
#define CAM_ID        "birdcam1"

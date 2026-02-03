# IPlugEffect
A basic volume control effect plug-in with IGraphics GUI

## License API quick tests
- `curl -X POST https://futureoneaudio.com/api/validate -H "Content-Type: application/json" -d "{\"serial\":\"FOCUS-2025-ABCD-1234-EFGH\"}"`
- `curl -X POST https://futureoneaudio.com/api/activate -H "Content-Type: application/json" -d "{\"serial\":\"FOCUS-2025-ABCD-1234-EFGH\",\"machineId\":\"TEST123\",\"machineName\":\"MyPC\"}"`

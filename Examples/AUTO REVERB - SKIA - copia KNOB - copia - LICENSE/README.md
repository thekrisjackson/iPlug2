# IPlugEffect
A basic volume control effect plug-in with IGraphics GUI

## License API quick tests
- `curl -X POST https://futureoneaudio.com/api/validate -H "Content-Type: application/json" -d "{\"serial\":\"FOCUS-2025-ABCD-1234-EFGH\"}"`
- `curl -X POST https://futureoneaudio.com/api/activate -H "Content-Type: application/json" -d "{\"serial\":\"FOCUS-2025-ABCD-1234-EFGH\",\"machineId\":\"TEST123\",\"machineName\":\"MyPC\"}"`
- `curl -X POST https://futureoneaudio.com/api/refresh -H "Content-Type: application/json" -d "{\"licenseToken\":\"<jwt>\"}"`

## RSA keys for RS256
Generate a 2048-bit key pair:
- `openssl genpkey -algorithm RSA -out license_private.pem -pkeyopt rsa_keygen_bits:2048`
- `openssl rsa -in license_private.pem -pubout -out license_public.pem`

Backend env var:
- `LICENSE_RSA_PRIVATE_KEY` should contain the full private key PEM (including header/footer).

Plugin config:
- Set `LICENSE_RSA_PUBLIC_KEY` in `config.h` to the public key PEM (including header/footer, with `\n`).

## Example activate response
```
{
  "ok": true,
  "activated": true,
  "licenseToken": "<jwt>",
  "expiresAt": 1738848000
}
```

## Example refresh response
```
{
  "ok": true,
  "licenseToken": "<jwt>",
  "expiresAt": 1741440000
}
```

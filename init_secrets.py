"""Generate private, per-device provisioning credentials once, without printing them."""
from pathlib import Path
import base64, os, secrets

path = Path(__file__).with_name("secrets.yaml")
if not path.exists():
    with os.fdopen(os.open(path, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600), 'w') as f:
        f.write("meter_api_key: " + base64.b64encode(secrets.token_bytes(32)).decode() + "\n")
        f.write(f'meter_setup_password: "{secrets.token_urlsafe(21)}"\n')

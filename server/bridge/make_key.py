"""Makes a new bridge key. Prints the key (goes in server/.env as BRIDGE_KEY, on the lab PC only)
and the SQL that registers its hash (run it in the Supabase SQL editor). The database only ever
stores the hash.

    python server/bridge/make_key.py "lab PC"
"""
import hashlib
import secrets
import sys

label = (sys.argv[1] if len(sys.argv) > 1 else "lab PC").replace("'", "")
key = secrets.token_urlsafe(32)
digest = hashlib.sha256(key.encode()).hexdigest()
print("BRIDGE_KEY (server/.env on the lab PC, nowhere else):\n")
print(f"  {key}\n")
print("SQL (Supabase > SQL Editor):\n")
print(f"  insert into bridge_keys (key_hash, label) values ('{digest}', '{label}');\n")
print("To revoke it later: delete from bridge_keys where label = '" + label + "';")

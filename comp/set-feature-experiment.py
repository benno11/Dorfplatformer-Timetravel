#!/usr/bin/env python3
"""Update one independently rolled-out feature in the API configuration."""
import base64
import json
import math
from pathlib import Path
import re
import sys

MAX_ID = 2_147_483_647
MAX_FEATURES = 256
MAX_BYTES = 65_536


def valid_percentage(value):
    return (type(value) in (int, float) and 0 <= value <= 100
            and math.isclose(value * 100, round(value * 100), rel_tol=0, abs_tol=1e-7))


def checked_features(document):
    if (type(document) is not dict or type(document.get("schema")) is not int
            or document["schema"] != 1 or type(document.get("features")) is not list
            or len(document["features"]) > MAX_FEATURES):
        raise ValueError("Invalid feature-experiment configuration")
    features = {}
    for entry in document["features"]:
        if type(entry) is not dict:
            raise ValueError("Feature must be an object")
        feature_id, percentage = entry.get("id"), entry.get("percentage")
        if (type(feature_id) is not int or not 1 <= feature_id <= MAX_ID
                or not valid_percentage(percentage)
                or feature_id in features):
            raise ValueError("Invalid or duplicate feature ID or percentage")
        features[feature_id] = percentage
    return features


def update_config(document, feature_id, percentage):
    features = checked_features(document)
    if type(feature_id) is not int or not 1 <= feature_id <= MAX_ID:
        raise ValueError("Feature ID must be between 1 and 2147483647")
    if not valid_percentage(percentage):
        raise ValueError("Percentage must be between 0 and 100 (up to two decimals)")
    if feature_id == 1 and percentage != 100:
        raise ValueError("Main menu feature 1 is permanent and must remain at 100%")
    features[feature_id] = percentage
    # Keep the reserved rollout for older clients when changing another feature.
    features[1] = 100
    if len(features) > MAX_FEATURES:
        raise ValueError("Too many features")
    return {"schema": 1, "features": [
        {"id": key, "percentage": value} for key, value in sorted(features.items())
    ]}


def prepare_request(response, feature_id, percentage):
    if not re.fullmatch(r"[1-9][0-9]{0,9}", feature_id):
        raise ValueError("Feature ID must be a positive decimal integer")
    if not re.fullmatch(r"(?:0|[1-9][0-9]?|100)(?:\.[0-9]{1,2})?", percentage):
        raise ValueError("Percentage must be from 0 to 100 (up to two decimals)")
    raw = base64.b64decode(response["content"])
    if len(raw) > MAX_BYTES:
        raise ValueError("Experiment configuration is too large")
    config = update_config(json.loads(raw), int(feature_id), float(percentage) if "." in percentage else int(percentage))
    content = (json.dumps(config, indent=2) + "\n").encode()
    return {"message": f"Set feature {feature_id} rollout to {percentage}%",
            "sha": response["sha"],
            "content": base64.b64encode(content).decode()}


if __name__ == "__main__":
    if len(sys.argv) != 5:
        raise SystemExit("usage: set-feature-experiment.py CURRENT_RESPONSE REQUEST FEATURE_ID PERCENTAGE")
    _, source, destination, feature_id, percentage = sys.argv
    request = prepare_request(json.loads(Path(source).read_text()), feature_id, percentage)
    Path(destination).write_text(json.dumps(request) + "\n")

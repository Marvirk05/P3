import csv
from datetime import datetime
from pathlib import Path

import joblib
import numpy as np
from sklearn.ensemble import IsolationForest

from indstillinger import HZ, VINDUE_SEKUNDER

MAPPE = Path(__file__).resolve().parent
DATA = MAPPE / "data"


def egenskaber(tal):
    # Tre egenskaber for hver akse: RMS, udsving og stærkeste frekvens.
    udsving = tal - np.mean(tal, axis=0)
    rms = np.sqrt(np.mean(udsving ** 2, axis=0))
    forskel = np.max(tal, axis=0) - np.min(tal, axis=0)
    spektrum = np.abs(np.fft.rfft(udsving * np.hanning(len(tal))[:, None], axis=0))
    spektrum[0] = 0
    frekvenser = np.fft.rfftfreq(len(tal), d=1 / HZ)
    top = frekvenser[np.argmax(spektrum, axis=0)]
    return list(rms) + list(forskel) + list(top)


def laes_data(fil):
    data = np.genfromtxt(fil, delimiter=",", names=True, ndmin=1)
    kolonner = ["index", "time_s", "x_raw", "y_raw", "z_raw", "x_g", "y_g", "z_g"]
    if list(data.dtype.names or []) != kolonner or len(data) < 2:
        raise ValueError("CSV-filen har forkert format eller for få målinger.")
    if not all(np.isfinite(data[k]).all() for k in kolonner):
        raise ValueError("CSV-filen indeholder tomme eller ugyldige tal.")
    indeks = data["index"]
    xyz = np.column_stack([data["x_raw"], data["y_raw"], data["z_raw"]])
    if np.any(indeks < 0) or np.any(indeks != np.floor(indeks)) or np.any(np.diff(indeks) <= 0):
        raise ValueError("Målingsnumrene er ugyldige, gentaget eller startet forfra.")
    if np.any(xyz != np.floor(xyz)) or np.any((xyz < -512) | (xyz > 511)):
        raise ValueError("Denne version kræver råværdier fra måleområdet +/-2 g.")
    if not np.allclose(data["time_s"], indeks / HZ, atol=0.000051, rtol=0):
        raise ValueError("Tidskolonnen passer ikke til HZ i indstillinger.py.")

    grupper = []
    intervaller = []
    afviste = 0
    antal = round(HZ * VINDUE_SEKUNDER)
    for start in range(0, len(xyz) - antal + 1, antal):
        slut = start + antal
        tal = xyz[start:slut]
        # Grupper med huller eller værdier på målegrænsen bruges ikke.
        if np.any(np.diff(indeks[start:slut]) != 1) or np.any((tal <= -512) | (tal >= 511)):
            afviste += 1
            continue
        grupper.append(egenskaber(tal))
        intervaller.append([int(indeks[start]), int(indeks[slut - 1])])
    print(f"{fil.name}: {len(grupper)} grupper brugt, {afviste} afvist, {len(xyz) % antal} målinger til overs.")
    if not grupper:
        raise ValueError("Ingen hele grupper uden huller eller værdier på målegrænsen.")
    return np.array(grupper), intervaller


def main():
    if not np.isfinite(HZ) or not np.isfinite(VINDUE_SEKUNDER) or HZ <= 0 or round(HZ * VINDUE_SEKUNDER) < 2:
        raise ValueError("Tjek HZ og VINDUE_SEKUNDER i indstillinger.py.")
    position = input("Position (rod, midt eller ende) [midt]: ").strip() or "midt"
    if position not in ["rod", "midt", "ende"]:
        raise ValueError("Vælg rod, midt eller ende.")
    normal_fil = DATA / "with bolt" / f"{position}.csv"
    standard = DATA / "no bolt" / f"{position}.csv"
    navn = input(f"CSV-fil til sammenligning [{standard}]: ").strip()
    test_fil = Path(navn).expanduser().resolve() if navn else standard
    if test_fil.stem in ["rod", "midt", "ende"] and test_fil.stem != position:
        raise ValueError("Filnavnet passer ikke til den valgte position.")
    if normal_fil.read_bytes() == test_fil.read_bytes():
        raise ValueError("Brug en anden optagelse til sammenligningen end til træningen.")
    normal, _ = laes_data(normal_fil)
    test, intervaller = laes_data(test_fil)
    if len(normal) < 2 or not np.any(np.ptp(normal, axis=0) > 0):
        raise ValueError("Der er for få forskellige normale grupper til en forsøgsmodel.")

    # Modellen lærer kun fra optagelsen med bolt på den valgte position.
    model = IsolationForest(random_state=42, contamination="auto")
    model.fit(normal)
    scorer = -model.score_samples(test)
    graense = -float(model.offset_)
    resultatmappe = MAPPE / "resultater" / datetime.now().strftime("%Y-%m-%d_%H-%M-%S-%f")
    resultatmappe.mkdir(parents=True)
    joblib.dump({"model": model, "position": position, "hz": HZ, "sekunder": VINDUE_SEKUNDER,
                 "graense": graense, "normal_fil": str(normal_fil), "maaleomraade_g": 2,
                 "status": "eksperimentel"}, resultatmappe / "model.joblib")
    with (resultatmappe / "resultater.csv").open("w", newline="", encoding="utf-8") as fil:
        skriver = csv.writer(fil)
        skriver.writerow(["position", "optagelse", "start_index", "slut_index", "score", "standardgraense", "resultat"])
        for interval, score in zip(intervaller, scorer):
            resultat = "afvigelse" if score > graense else "ligner_reference"
            skriver.writerow([position, str(test_fil), interval[0], interval[1], score, graense, resultat])
    print(f"{sum(scorer > graense)} af {len(test)} grupper ligger over modellens standardgrænse.")
    print("Dette er en forsøgsmodel. Grænsen er ikke kalibreret, og resultatet er ikke en målt træfsikkerhed.")
    print("Model og resultater er gemt i:", resultatmappe)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError) as fejl:
        print("Fejl:", fejl)
        raise SystemExit(1)

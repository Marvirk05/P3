import os
import smtplib
from email.message import EmailMessage


class EmailNotifier:
    def __init__(self, to_addrs, host="smtp.gmail.com", port=465):
        self.from_addr = "aaucomtekp3@gmail.com"
        # Accept either one address (string) or several (list)
        self.to_addrs = [to_addrs] if isinstance(to_addrs, str) else list(to_addrs)
        self.password = os.environ["GMAIL_APP_PASSWORD"]
        self.host = host
        self.port = port

    def send(self, subject, body):
        msg = EmailMessage()
        msg["From"] = self.from_addr
        msg["To"] = ", ".join(self.to_addrs)
        msg["Subject"] = subject
        msg.set_content(body)

        with smtplib.SMTP_SSL(self.host, self.port) as server:
            server.login(self.from_addr, self.password)
            server.send_message(msg)

    def blade_warning(self, blade_nm):
        self.send(
            "Windtubine Inspection Required",
            f"Windturbine blade warning! Blade: {blade_nm} requires inspection.",
        )

if __name__ == "__main__":
    notifier = EmailNotifier("nesbitmartin9@gmail.com")
    notifier.blade_warning(1)

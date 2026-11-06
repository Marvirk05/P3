import smtplib
import os

def prompt(title):
    return input(title).strip()

from_addr = "aaucomtekp3@gmail.com"
to_addrs  = prompt("To: ").split()
print("Enter message, end with ^D (Unix) or ^Z (Windows):")

# Add the From: and To: headers at the start!
lines = [f"From: {from_addr}", f"To: {', '.join(to_addrs)}", ""]
while True:
    try:
        line = input()
    except EOFError:
        break
    else:
        lines.append(line)

msg = "\r\n".join(lines)
print("Message length is", len(msg))

server = smtplib.SMTP_SSL("smtp.gmail.com", 465)
server.login(from_addr, os.environ["GMAIL_APP_PASSWORD"])
server.sendmail(from_addr, to_addrs, msg)
server.quit()
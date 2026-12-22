# Starts SearchX persistent C++ daemon (:4101), Express API (:4000), and Next.js Web UI (:3000)
# Prerequisites (Automatic Windows services):
#   - postgresql-x64-19 (port 5432)
#   - Memurai           (port 6379)

$env:Path += ";C:\Program Files\PostgreSQL\19\bin"

Write-Host "Starting C++ Query Daemon (127.0.0.1:4101)..." -ForegroundColor Magenta
Start-Process powershell -ArgumentList "-NoExit", "-Command", "C:\coding\web\first\engine\build\searchx_engine.exe --index C:\coding\web\first\data\index\main.srhx --serve 4101"

Start-Sleep -Seconds 1

Write-Host "Starting SearchX API (http://localhost:4000)..." -ForegroundColor Cyan
Start-Process powershell -ArgumentList "-NoExit", "-Command", "cd C:\coding\web\first\server; npm start"

Start-Sleep -Seconds 2

Write-Host "Starting SearchX Web (http://localhost:3000)..." -ForegroundColor Green
Start-Process powershell -ArgumentList "-NoExit", "-Command", "cd C:\coding\web\first\web; npm run start"

Write-Host "`nSearchX is launching!" -ForegroundColor Yellow
Write-Host "  Search UI:  http://localhost:3000"
Write-Host "  Admin UI:   http://localhost:3000/admin (use ADMIN_API_KEY from .env)"
Write-Host "  API Health: http://localhost:4000/api/health"

#pragma once

#include <memory>
#include <string_view>

namespace CosAdaptive::Clipping
{
	class Runtime final
	{
	public:
		static Runtime& GetSingleton();

		void Register();
		void SetTuning(int a_surfaceStrength, int a_toeStrength, bool a_islandCleanup);
		void RequestEvaluation(std::string_view a_reason);
		void RestoreNow(std::string_view a_reason);
		void OnDisable(std::string_view a_reason);

	private:
		struct Impl;

		Runtime();
		~Runtime();
		Runtime(const Runtime&) = delete;
		Runtime& operator=(const Runtime&) = delete;

		std::unique_ptr<Impl> m_impl;
	};
}
